#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Syntax-check sources of the macOS build with the exact flags CMake uses, and summarize errors.

Usage: python3 port/compile_check.py [--build DIR] [--jobs N] [--all-errors] [--top N] [SOURCE ...]

DIR is a configured CMake build directory (default build/macos). With no SOURCE, every source
in its compile database is checked. Prints a count of files with errors, the most common
messages, and, for each failing file, its first errors.
"""
import argparse
import collections
import json
import os
import re
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ERROR = re.compile(r"^(?P<file>[^:\n]+):(?P<line>\d+):\d+: (?:fatal )?error: (?P<msg>.*)$", re.M)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--build", type=Path, default=ROOT / "build/macos")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--all-errors", action="store_true", help="no per-file error limit")
    ap.add_argument("--top", type=int, default=40, help="how many common messages to print")
    ap.add_argument("--quiet", action="store_true", help="only the summary, not each file")
    ap.add_argument("sources", nargs="*", type=Path)
    args = ap.parse_args(argv)

    db = json.loads((args.build / "compile_commands.json").read_text())
    entries = {Path(e["file"]).resolve(): e for e in db}
    if args.sources:
        missing = [s for s in args.sources if s.resolve() not in entries]
        if missing:
            sys.exit("not in the compile database: " + ", ".join(map(str, missing)))
        todo = [entries[s.resolve()] for s in args.sources]
    else:
        todo = list(entries.values())

    def one(entry):
        cmd = shlex.split(entry["command"])
        out = cmd.index("-o")
        del cmd[out:out + 2]
        cmd += ["-fsyntax-only"] + (["-ferror-limit=0"] if args.all_errors else [])
        proc = subprocess.run(cmd, cwd=entry["directory"], capture_output=True, text=True, errors="replace")
        return entry["file"], proc.returncode, proc.stderr

    with ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(one, todo))

    failed = [(f, log) for f, rc, log in results if rc != 0]
    common = collections.Counter()
    for _, log in failed:
        for m in ERROR.finditer(log):
            common[re.sub(r"'[^']*'", "'X'", m.group("msg"))] += 1
    print(f"{len(results) - len(failed)}/{len(results)} sources compile; {len(failed)} fail")
    for msg, n in common.most_common(args.top):
        print(f"{n:6d}  {msg}")
    if not args.quiet:
        for f, log in sorted(failed):
            errors = [m.group(0).replace(str(ROOT) + "/", "") for m in ERROR.finditer(log)]
            print(f"--- {Path(f).relative_to(ROOT)}: {len(errors)} errors")
            for line in errors[:6]:
                print("   ", line)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
