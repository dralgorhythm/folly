#!/usr/bin/env python3
"""The CATHODE reference (tests/ref, #368) is the translator's alone: fails if anything but tests/ref/ref.cmake's own targets reaches it.

    tools/check_ref.py

tests/ref holds the retired engine (its DSP fork with Plaits, the lean voice, the patch map, the wave store, the app files that knew it)
so tools/prism_translate can grade PRISM against CATHODE. None of it may reach the board or the web: no file under firmware/ or web/
names tests/ref or cathode_ref_dsp, tests/CMakeLists.txt only includes ref/ref.cmake, and in ref.cmake only prism_translate and
wt_pyramid link the reference's library.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ALLOWED_TARGETS = {"prism_translate", "wt_pyramid"}
TEXT = (".c", ".cc", ".cpp", ".h", ".hpp", ".inc", ".cmake", ".txt", ".js", ".mjs", ".py", ".sh", ".ld", ".json", ".html")


def main():
    bad = []
    for top in ("firmware", "web"):
        for d, dirs, files in os.walk(os.path.join(ROOT, top)):
            dirs[:] = [x for x in dirs if not x.startswith("build")]
            for f in files:
                if f.endswith(TEXT) or f == "CMakeLists.txt":
                    p = os.path.join(d, f)
                    t = open(p, errors="ignore").read()
                    if "tests/ref" in t or "cathode_ref_dsp" in t or "ref/ref.cmake" in t:
                        bad.append(f"{os.path.relpath(p, ROOT)} names the CATHODE reference")
    tests = open(os.path.join(ROOT, "tests/CMakeLists.txt")).read()
    for line in tests.splitlines():
        if ("ref/" in line or "cathode_ref_dsp" in line) and not line.lstrip().startswith(("#", "include(ref/ref.cmake)")):
            bad.append(f"tests/CMakeLists.txt reaches the reference: {line.strip()}")
    ref = open(os.path.join(ROOT, "tests/ref/ref.cmake")).read()
    for m in re.finditer(r"target_link_libraries\((\w+)[^)]*cathode_ref_dsp", ref):
        if m.group(1) not in ALLOWED_TARGETS:
            bad.append(f"tests/ref/ref.cmake links {m.group(1)} to the reference (only {', '.join(sorted(ALLOWED_TARGETS))} may)")
    for b in bad:
        print("FAIL", b)
    if not bad:
        print("the CATHODE reference reaches only prism_translate and wt_pyramid")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
