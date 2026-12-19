#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Write port/sdl/menu/dialog_templates.inc from the dialog templates in src/resources/gamemd.rc.

Usage: python3 port/sdl/menu/gen_dialogs.py

Every DIALOG/DIALOGEX block becomes one RA2MenuDialogTemplate with its controls, in dialog
units and in the order of the template; styles are resolved to their documented Win32 values.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
RC = ROOT / "src/resources/gamemd.rc"
IDS = ROOT / "src/resources/resource_ids.h"
OUT = Path(__file__).resolve().parent / "dialog_templates.inc"

STYLES = {
    "WS_POPUP": 0x80000000, "WS_CHILD": 0x40000000, "WS_VISIBLE": 0x10000000,
    "WS_DISABLED": 0x08000000, "WS_CAPTION": 0x00C00000, "WS_BORDER": 0x00800000,
    "WS_VSCROLL": 0x00200000, "WS_HSCROLL": 0x00100000, "WS_SYSMENU": 0x00080000,
    "WS_GROUP": 0x00020000, "WS_TABSTOP": 0x00010000,
    "DS_SYSMODAL": 0x02, "DS_MODALFRAME": 0x80, "DS_CENTER": 0x800,
    "WS_EX_TRANSPARENT": 0x20,
    "BS_DEFPUSHBUTTON": 0x1, "BS_AUTOCHECKBOX": 0x3, "BS_GROUPBOX": 0x7,
    "BS_AUTORADIOBUTTON": 0x9, "BS_OWNERDRAW": 0xB, "BS_CENTER": 0x300, "BS_TOP": 0x400,
    "BS_MULTILINE": 0x2000, "BS_NOTIFY": 0x4000, "BS_FLAT": 0x8000,
    "SS_CENTER": 0x1, "SS_RIGHT": 0x2, "SS_BLACKRECT": 0x4, "SS_GRAYRECT": 0x5,
    "SS_WHITERECT": 0x6, "SS_BLACKFRAME": 0x7, "SS_LEFTNOWORDWRAP": 0xC,
    "SS_CENTERIMAGE": 0x200,
    "ES_MULTILINE": 0x4, "ES_PASSWORD": 0x20, "ES_AUTOHSCROLL": 0x80, "ES_NOHIDESEL": 0x100,
    "ES_READONLY": 0x800, "ES_WANTRETURN": 0x1000, "ES_NUMBER": 0x2000,
    "LBS_NOTIFY": 0x1, "LBS_SORT": 0x2, "LBS_MULTIPLESEL": 0x8, "LBS_OWNERDRAWFIXED": 0x10,
    "LBS_HASSTRINGS": 0x40, "LBS_NOINTEGRALHEIGHT": 0x100, "LBS_NOSEL": 0x4000,
    "CBS_DROPDOWN": 0x2, "CBS_DROPDOWNLIST": 0x3, "CBS_OWNERDRAWFIXED": 0x10,
    "CBS_AUTOHSCROLL": 0x40, "CBS_SORT": 0x100, "CBS_HASSTRINGS": 0x200,
    "TBS_TOP": 0x4, "TBS_BOTH": 0x8, "TBS_NOTICKS": 0x10,
    "LVS_REPORT": 0x1, "LVS_SORTASCENDING": 0x10, "LVS_EDITLABELS": 0x200,
}

KINDS = {
    "button": "RA2MENU_BUTTON", "static": "RA2MENU_STATIC", "edit": "RA2MENU_EDIT",
    "listbox": "RA2MENU_LISTBOX", "combobox": "RA2MENU_COMBOBOX",
    "msctls_trackbar32": "RA2MENU_TRACKBAR", "syslistview32": "RA2MENU_LISTVIEW",
    "systabcontrol32": "RA2MENU_TAB", "msctls_progress32": "RA2MENU_PROGRESS",
    "scrollbar": "RA2MENU_SCROLLBAR", "msctls_hotkey32": "RA2MENU_HOTKEY",
}


def load_ids():
    ids = {"IDOK": 1, "IDCANCEL": 2, "IDABORT": 3, "IDRETRY": 4, "IDIGNORE": 5, "IDYES": 6,
           "IDNO": 7, "IDC_STATIC": -1}
    for m in re.finditer(r"^#define\s+(\w+)\s+(-?\w+)", IDS.read_text(), re.M):
        ids[m.group(1)] = int(m.group(2), 0)
    return ids


def split_args(text):
    args, cur, quoted = [], "", False
    i = 0
    while i < len(text):
        c = text[i]
        if quoted:
            cur += c
            if c == '"':
                if i + 1 < len(text) and text[i + 1] == '"':
                    cur += '"'
                    i += 1
                else:
                    quoted = False
        elif c == '"':
            quoted = True
            cur += c
        elif c == ",":
            args.append(cur.strip())
            cur = ""
        else:
            cur += c
        i += 1
    args.append(cur.strip())
    return args


def eval_style(expr, base=0):
    value = base
    negate = False
    for tok in re.split(r"\s*\|\s*", expr.strip()):
        tok = tok.strip()
        if not tok:
            continue
        if tok.startswith("NOT "):
            negate, tok = True, tok[4:].strip()
        if re.fullmatch(r"-?(0x[0-9a-fA-F]+|\d+)", tok):
            bits = int(tok, 0) & 0xFFFFFFFF
        elif tok in STYLES:
            bits = STYLES[tok]
        else:
            sys.exit("unknown style " + tok)
        value = (value & ~bits) if negate else (value | bits)
        negate = False
    return value & 0xFFFFFFFF


def number(tok, ids):
    tok = tok.strip()
    if re.fullmatch(r"-?(0x[0-9a-fA-F]+|\d+)", tok):
        return int(tok, 0)
    if tok in ids:
        return ids[tok]
    sys.exit("unknown id " + tok)


def main():
    ids = load_ids()
    lines = RC.read_text(encoding="latin-1").split("\n")
    dialogs = []
    i = 0
    while i < len(lines):
        m = re.match(r"^(\w+)\s+DIALOG(?:EX)?\s+(-?\d+),\s*(-?\d+),\s*(\d+),\s*(\d+)", lines[i])
        if not m:
            i += 1
            continue
        did = number(m.group(1), ids)
        w, h = int(m.group(4)), int(m.group(5))
        style = 0
        i += 1
        while lines[i].strip() != "BEGIN":
            s = lines[i].strip()
            if s.startswith("STYLE"):
                style = eval_style(s[5:])
            i += 1
        i += 1
        controls = []
        while lines[i].strip() != "END":
            s = lines[i].strip()
            while s.endswith(",") or (i + 1 < len(lines) and lines[i + 1].startswith("            ")):
                i += 1
                s += " " + lines[i].strip()
            if s.startswith("CONTROL"):
                a = split_args(s[7:].strip())
                text = a[0]
                cid = number(a[1], ids)
                cls = a[2].strip('"').lower()
                cstyle = eval_style(a[3], 0x50000000)
                x, y, cw, ch = (int(v) for v in a[4:8])
                ex = eval_style(a[8]) if len(a) > 8 else 0
                kind = KINDS.get(cls)
                if kind is None:
                    sys.exit("unknown control class " + cls)
                controls.append((text, cid, kind, cstyle, ex, x, y, cw, ch))
            i += 1
        dialogs.append((did, w, h, style, controls))
        i += 1

    out = [
        "// SPDX-License-Identifier: GPL-3.0-or-later",
        "// Copyright 2026 ra2-decomp contributors",
        "// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors",
        "// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).",
        "// Generated by gen_dialogs.py from src/resources/gamemd.rc.",
        "",
    ]
    for n, (did, w, h, style, controls) in enumerate(dialogs):
        out.append("static RA2MenuControlTemplate const Dialog_%d_Controls[] = {" % n)
        for c in controls:
            out.append('\t{%s, %d, %s, 0x%08X, 0x%X, %d, %d, %d, %d},' % c)
        if not controls:
            out.append("\t{NULL, 0, RA2MENU_STATIC, 0, 0, 0, 0, 0, 0},")
        out.append("};")
    out.append("")
    out.append("static RA2MenuDialogTemplate const DialogTemplates[] = {")
    for n, (did, w, h, style, controls) in enumerate(dialogs):
        out.append("\t{%d, %d, %d, 0x%08X, %d, Dialog_%d_Controls}," % (did, w, h, style, len(controls), n))
    out.append("};")
    OUT.write_text("\n".join(out) + "\n")
    print("wrote %d dialogs to %s" % (len(dialogs), OUT))


if __name__ == "__main__":
    main()
