#!/usr/bin/env python3
"""Label lint (control-clarity rule 2): device text never numbers a knob. A string literal in firmware/src/app or firmware/src/gfx that says
T1..T4, B1..B4 or KNOB n fails: name the knob by its label instead (docs/CONTROLS.md lists them). Comments are not device text and are skipped.
A literal that must keep one carries `// label-ok: <reason>` on its line.   python3 tools/label_lint.py"""
import pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DIRS = ["firmware/src/app", "firmware/src/gfx"]
LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')
BAD = re.compile(r"\b[TB][1-4]\b|\bKNOB [0-9]", re.I)

def strip_comment(line):
    out, q = [], False
    for i, ch in enumerate(line):
        if ch == '"' and (i == 0 or line[i - 1] != "\\"): q = not q
        if not q and line.startswith("//", i): break
        out.append(ch)
    return "".join(out)

found = 0
for d in DIRS:
    for p in sorted((ROOT / d).rglob("*")):
        if p.suffix not in (".cpp", ".h"): continue
        for n, line in enumerate(p.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if "label-ok:" in line or line.lstrip().startswith(("//", "*", "#include")): continue
            for lit in LIT.findall(strip_comment(line)):
                if BAD.search(lit):
                    print(f"{p.relative_to(ROOT)}:{n}: \"{lit}\" numbers a knob: name its label (docs/CONTROLS.md)")
                    found += 1
print(f"label lint: {found} finding(s)")
sys.exit(1 if found else 0)
