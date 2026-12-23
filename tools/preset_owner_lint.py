#!/usr/bin/env python3
"""Whose a preset is, is asked and never worked out: app/PresetFile.h presetOwner and tools/prs.py owner() are the only places that know the
numbers (docs/PRESETS_AND_WAVETABLES.md). The factory has two ranges, one on each side of the player's, so "is it 1000 or more?" is wrong.

    tools/preset_owner_lint.py               every firmware, web and tool source; exit 1 on a finding
    tools/preset_owner_lint.py --against PRESET_TEST   prs.owner says of every number what presetOwner does (the program prints it: preset_test --owners)
    tools/preset_owner_lint.py --self-test

A finding is a comparison with one of the ranges' constants, or of something called an id or a preset with one of their numbers.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KNOWS = {"firmware/src/app/PresetFile.h", "tools/prs.py", "tools/preset_owner_lint.py"}
TOPS = (("firmware/src", (".h", ".cpp", ".inc")), ("web/src", (".h", ".cpp", ".js", ".mjs")), ("tools", (".py", ".cpp", ".h")))
NUMBER = r"(?:899|900|999|1000|32000|32001|32767)\b"
CONST = r"(?:kPreset(?:BuiltinFirst|FirstUser|UserMax|FactoryMore(?:Max)?)|(?:prs\.)?FIRST_USER_ID)\b"
OP = r"(?:<=|>=|==|!=|(?<![<>-])[<>](?![<>]))"
NAMED = r"(?:\b(?:\w*[pP]reset(?:Id(?:At)?)?|id|pid|\w+Id|\w+_id)(?:\[[^\]]*\]|\(\w*\))?|\[[\"']id[\"']\])"
FINDS = [re.compile(p) for p in (rf"{OP}\s*{CONST}", rf"\b{CONST}\s*{OP}", rf"{NAMED}\s*{OP}\s*{NUMBER}", rf"\b{NUMBER}\s*{OP}\s*(?:\w+(?:\.|->))*{NAMED}")]


def findings(line):
    code = re.split(r"//|(?<!\S)#(?!include)", line, maxsplit=1)[0]
    return any(p.search(code) for p in FINDS)


def self_test():
    bad = ["if (id >= kPresetFirstUser) x();", "return id < kPresetBuiltinFirst;", "if (s.preset >= 1000)", 'if p["id"] < 900:', "if 1000 <= pid:", "x = kPresetUserMax < id;",
           "overwriteId < 1000 ? -1 : 0", "while pid >= prs.FIRST_USER_ID:", "if (presetIdAt(k) > 999)"]
    good = ["presetOwner(id) == PresetOwner::Player", "int id = kPresetFirstUser;", "return kPresetBuiltinFirst + k;", "if (id < 100)", "// ids >= 1000 are the player's", "v < 1000",
            "pid = prs.FIRST_USER_ID", "if (hz >= 1000)", "const int row = id - kPresetBuiltinFirst;", "for (int id = kPresetBuiltinFirst; presetExists(id); ++id)"]
    wrong = [s for s in bad if not findings(s)] + [s for s in good if findings(s)]
    print("\n".join("self-test: wrong about: " + s for s in wrong) or f"self-test: {len(bad)} comparisons reported, {len(good)} lines let through")
    return 1 if wrong else 0


def against(program):
    import prs
    said = {}
    for line in subprocess.run([program, "--owners"], capture_output=True, text=True, check=True).stdout.splitlines():
        lo, hi, who = line.split(" ", 2)
        said.update(dict.fromkeys(range(int(lo), int(hi) + 1), None if who == "none" else who))
    wrong = [i for i in range(65536) if i not in said or prs.owner(i) != said[i]]
    for i in wrong[:5]:
        print(f"FAIL {i}: PresetFile.h says {said.get(i, 'nothing')}, prs.py says {prs.owner(i)}")
    print(f"preset_owner: {len(said)} numbers, {len(wrong)} told apart by app/PresetFile.h presetOwner and tools/prs.py OWNERS")
    return 1 if wrong else 0


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--against":
        return against(sys.argv[2])
    if "--self-test" in sys.argv[1:]:
        return self_test()
    bad = 0
    for top, kinds in TOPS:
        for d, dirs, files in os.walk(os.path.join(ROOT, top)):
            dirs.sort()
            for f in sorted(files):
                rel = os.path.relpath(os.path.join(d, f), ROOT)
                if not f.endswith(kinds) or rel in KNOWS:
                    continue
                for n, line in enumerate(open(os.path.join(ROOT, rel), encoding="utf-8", errors="replace"), 1):
                    if findings(line):
                        bad += 1
                        print(f"FAIL {rel}:{n}: {line.strip()[:140]}")
    print(f"preset_owner: {bad} finding(s)" + (": ask presetOwner (app/PresetFile.h) or prs.owner whose a number is" if bad else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
