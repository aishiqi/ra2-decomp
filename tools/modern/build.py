#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build gamemd.exe from src/ with the current Visual C++ toolset (x86), not VC6.

This build is for running and debugging the game, not for matching: nothing it
produces is compared with the original. It reads the same headers as the checker
(the TibSun archive with include/ over it), assembles the archived and reconstructed
assembly as tools/exelink/build.py does, and links at linker-chosen addresses.

Run it from an x86 Developer Command Prompt (cl, ml, link and lib on PATH):

    uv run tools/modern/build.py [--jobs N] [--only src/a.cpp ...] [--no-link]
                                 [--artwork-from orig/gamemd.exe]

Everything goes under build/modern/: obj/, logs/ (one compiler log per failing
source), summary.json and gamemd.exe.
"""
import argparse
import collections
import json
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "exelink"))
sys.path.insert(0, str(HERE.parent))
import check  # noqa: E402
import comdatize  # noqa: E402
import implib  # noqa: E402
from native_retire import retire_data  # noqa: E402

ROOT = check.ROOT
WORK = ROOT / "build/modern"
OBJDIR = WORK / "obj"
LOGDIR = WORK / "logs"

# x87 code, the fastcall default and the older language rules VC6 accepted.
CFLAGS = [
    "/nologo", "/c", "/O2", "/Oy-", "/Gr", "/GR", "/GS-", "/MT", "/arch:IA32",
    "/std:c++14", "/permissive", "/Zc:forScope-", "/Zc:wchar_t-", "/Zc:strictStrings-",
    "/Zc:threadSafeInit-", "/Zc:sizedDealloc-", "/Zc:twoPhase-", "/Zc:inline-",
    "/W1", "/wd4996", "/wd4229", "/wd4005", "/wd4530", "/wd4509", "/Z7",
    "/DWIN32", "/DNDEBUG", "/DRA2_MODERN_MSVC", "/D_ALLOW_KEYWORD_MACROS", "/D_CONST_RETURN=",
    "/D_CRT_SECURE_NO_WARNINGS", "/D_CRT_NONSTDC_NO_DEPRECATE", "/D_WINSOCK_DEPRECATED_NO_WARNINGS",
    "/D_USE_32BIT_TIME_T", "/DWINVER=0x0400", "/D_WIN32_WINNT=0x0400", "/D_WIN32_IE=0x0400",
]
ASMFLAGS = ["/nologo", "/c", "/coff", "/Cx"]
LINKFLAGS = [
    "/NOLOGO", "/SUBSYSTEM:WINDOWS", "/MACHINE:X86", "/BASE:0x400000", "/FIXED",
    "/DYNAMICBASE:NO", "/NXCOMPAT:NO", "/SAFESEH:NO", "/LARGEADDRESSAWARE:NO",
    "/OPT:REF", "/OPT:NOICF", "/DEBUG", "/INCREMENTAL:NO",
]
LIBS = [
    "kernel32.lib", "user32.lib", "gdi32.lib", "advapi32.lib", "shell32.lib", "ole32.lib",
    "oleaut32.lib", "winmm.lib", "wsock32.lib", "ddraw.lib", "dsound.lib", "version.lib",
    "comctl32.lib", "imm32.lib", "dxguid.lib", "uuid.lib", "comsupp.lib",
    "legacy_stdio_definitions.lib",
]
DIAGNOSTIC = re.compile(r"\b(?:fatal )?error ([A-Z]+\d+)\s*:")


def sources(only):
    found = sorted(p for ext in ("*.cpp", "*.asm") for p in (ROOT / "src").rglob(ext))
    if not only:
        return found
    wanted = {p.resolve() for p in only}
    return [p for p in found if p.resolve() in wanted]


def tool(name):
    path = shutil.which(name)
    if path is None:
        raise SystemExit(f"{name} is not on PATH: run from an x86 Developer Command Prompt")
    return path


def compile_cpp(src, out, headers):
    extra = [f"/I{headers / 'vqalib'}"] if (headers / "vqalib").is_dir() else []
    cmd = [tool("cl"), *CFLAGS, f"/FI{HERE / 'compat.h'}", f"/I{headers}", *extra, f"/Fo{out}", str(src)]
    return subprocess.run(cmd, capture_output=True, text=True, errors="replace", cwd=ROOT)


def assemble(src, out):
    source = src if check.is_reconstructed(src) else check.archived_asm(src)
    if source is None:
        return None
    # An archive copy assembles beside the archive's .inc files.
    cmd = [tool("ml"), *ASMFLAGS, f"/Fo{out}", str(source)]
    return subprocess.run(cmd, capture_output=True, text=True, errors="replace", cwd=source.parent)


def reconstructed_exports(objects):
    import coffgen

    exports = {}
    for src, obj in objects:
        if check.is_reconstructed(src):
            key = src.relative_to(check.RA2ASM).as_posix()
            exports[key] = sorted(name for _, name, _, section, scl, _ in coffgen.read_symbols(obj.read_bytes())
                                  if section > 0 and scl == coffgen.CLASS_EXTERNAL)
    return exports


def retire_archived(assembled):
    """Drop archive routines that src/ra2asm/ rebuilds, as tools/exelink/build.py does."""
    rebuilt = reconstructed_exports(assembled)
    routines = set().union(*rebuilt.values()) if rebuilt else set()
    starts = check.asm_object_starts()
    for src, obj in assembled:
        data = obj.read_bytes()
        boundaries = starts.get(src.relative_to(ROOT).as_posix(), ())
        if check.is_reconstructed(src):
            for symbol in boundaries:
                data = comdatize.split(data, symbol)
        else:
            data = comdatize.retire(data, routines, boundaries)
            owner = src.relative_to(ROOT / "src").as_posix()
            if owner in rebuilt:
                data = retire_data(data, rebuilt[owner])
        obj.write_bytes(comdatize.ungroup_retired(comdatize.comdatize(data)[0]))


def resources(artwork_from):
    """The game's Win32 resources: templates from src/resources, icons and cursors from your exe."""
    out = WORK / "res"
    out.mkdir(parents=True, exist_ok=True)
    rc = ROOT / "src/resources/gamemd.rc"
    subprocess.run([tool("rc"), "/nologo", "/fo", str(out / "templates.res"), str(rc)], check=True, cwd=out)
    if artwork_from is None:
        return out / "templates.res"
    import csv
    import native_resources
    import rsrc_pack

    raw, rva = native_resources.resource_section(artwork_from)
    slots = rsrc_pack.leaves(raw, rva)
    with rc.with_name("artwork_groups.csv").open(newline="") as manifest:
        groups = [(r["kind"], int(r["ordinal"]), int(r["language"])) for r in csv.DictReader(manifest)]
    assets = rsrc_pack.artwork(raw, slots, groups)
    merged = native_resources.merge_resources((out / "templates.res").read_bytes(), assets)
    (out / "game.res").write_bytes(merged)
    return out / "game.res"


def link(objects, artwork_from):
    bink = WORK / "binkw32.lib"
    implib.build_from_def(HERE.parent / "exelink/binkw32.def", bink)
    image = WORK / "gamemd.exe"
    image.unlink(missing_ok=True)
    lines = LINKFLAGS + [f'"/OUT:{image}"', f'"/MAP:{image.with_suffix(".map")}"',
                         f'"/PDB:{image.with_suffix(".pdb")}"']
    lines += [f'"{obj}"' for obj in objects]
    lines.append(f'"{resources(artwork_from)}"')
    lines += LIBS + [f'"{bink}"']
    rsp = WORK / "link.rsp"
    rsp.write_text("\n".join(lines) + "\n", encoding="utf-8")
    proc = subprocess.run([tool("link"), f"@{rsp}"], capture_output=True, text=True, errors="replace")
    log = proc.stdout + proc.stderr
    (WORK / "link.log").write_text(log, encoding="utf-8")
    return proc.returncode == 0 and image.is_file(), log


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--only", nargs="*", type=Path, help="compile just these sources")
    ap.add_argument("--no-link", action="store_true")
    ap.add_argument("--artwork-from", type=Path, help="link resources, taking icons and cursors from this exe")
    args = ap.parse_args(argv)

    if not check.TIBSUN.is_dir():
        raise SystemExit(f"{check.TIBSUN} is missing: clone the TibSun archive (tools/setup_toolchain.sh)")
    todo = sources(args.only)
    OBJDIR.mkdir(parents=True, exist_ok=True)
    LOGDIR.mkdir(parents=True, exist_ok=True)
    headers = check.prepare_headers(None)
    failed, built = {}, {}

    def one(src):
        rel = src.relative_to(ROOT)
        out = OBJDIR / rel.with_suffix(".obj")
        out.parent.mkdir(parents=True, exist_ok=True)
        out.unlink(missing_ok=True)
        log_path = LOGDIR / rel.with_suffix(".log")
        proc = compile_cpp(src, out, headers) if src.suffix == ".cpp" else assemble(src, out)
        log = "not a copy of an archive .asm file" if proc is None else proc.stdout + proc.stderr
        if proc is None or proc.returncode != 0 or not out.is_file():
            log_path.parent.mkdir(parents=True, exist_ok=True)
            log_path.write_text(log.replace(str(headers), "<hdr>"), encoding="utf-8")
            failed[rel.as_posix()] = log
        else:
            log_path.unlink(missing_ok=True)
            built[src] = out

    try:
        with ThreadPoolExecutor(args.jobs) as pool:
            list(pool.map(one, todo))
    finally:
        shutil.rmtree(headers, ignore_errors=True)

    assembled = [(src, obj) for src, obj in sorted(built.items()) if src.suffix == ".asm"]
    if assembled:
        retire_archived(assembled)

    codes = collections.Counter()
    for log in failed.values():
        codes.update(set(DIAGNOSTIC.findall(log)))
    summary = {"sources": len(todo), "built": len(built), "failed": sorted(failed),
               "error_codes": dict(codes.most_common())}
    print(f"{len(built)}/{len(todo)} sources built; {len(failed)} failed")
    for rel, log in sorted(failed.items()):
        errors = [line.replace(str(ROOT), "").strip() for line in log.splitlines() if DIAGNOSTIC.search(line)]
        print(f"--- {rel}: {len(errors)} errors")
        for line in errors[:8]:
            print("   ", line)

    linked = False
    if not args.no_link and not args.only and not failed:
        objects = [OBJDIR / p.relative_to(ROOT).with_suffix(".obj") for p in todo]
        literals = OBJDIR / "vc6_literals.obj"
        proc = subprocess.run([tool("ml"), *ASMFLAGS, f"/Fo{literals}", str(HERE / "vc6_literals.asm")],
                              capture_output=True, text=True, errors="replace")
        if proc.returncode != 0:
            raise SystemExit(proc.stdout + proc.stderr)
        objects.append(literals)
        linked, log = link(objects, args.artwork_from)
        problems = [line for line in log.splitlines() if " error " in line or "warning LNK" in line]
        summary["link_problems"] = len(problems)
        print(f"link: {'ok' if linked else 'FAILED'}; {len(problems)} problems")
        for line in problems[:200]:
            print("   ", line.strip())
    summary["linked"] = linked
    (WORK / "summary.json").write_text(json.dumps(summary, indent=1) + "\n", encoding="utf-8")
    return 0 if (not failed and (linked or args.no_link or args.only)) else 1


if __name__ == "__main__":
    sys.exit(main())
