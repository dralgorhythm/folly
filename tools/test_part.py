#!/usr/bin/env python3
"""The host tests in two parts, so CI builds and runs them on two machines at once (check_all.sh --part, ci.yml's T1).

    tools/test_part.py BUILD_DIR content|tests programs   the programs that part has to build
    tools/test_part.py BUILD_DIR content|tests ctest      the ctest arguments that run its tests

content  what check_all.sh measures on the presets, kits and packs, and the tests named in CONTENT
tests    everything else: a new test or program is here without being named, so the two always make the whole

CONTENT evens the two out: tests that run long and build little that the measuring doesn't. The halves' times are the two T1 jobs' own; when they
drift more than a minute apart, move a name. (Numbers on 2026-12-22: about 290 s each on a usual change, 490 s as one.)
"""
import os, re, sys

CONTENT = ["bank_preset", "films", "fuzz_project", "long_play", "play_race", "pool_peaks", "starter_level", "take", "text_fit"]
MEASURING = ["bake_banks", "card_kit", "phrase_card", "preset_lab", "web_state"]   # check_all.sh's steps after the tests run these


def tests_of(build):
    """{test: the programs of this build its command names}, from the files ctest reads (they are there before anything is built)."""
    out = {}
    for d in (build, os.path.join(build, "play")):
        for line in open(os.path.join(d, "CTestTestfile.cmake")):
            m = re.match(r'add_test\((?:\[=*\[|")(.+?)(?:\]=*\]|") (.*)\)$', line)   # [=[name]=], and "name" since CMake 4.5
            if m:
                out[m[1]] = {os.path.basename(p) for p in re.findall(r'"([^"]+)"', m[2])}
    return out


def split(tests, programs):
    """({part: programs to build}, the tests or programs named here that are gone)"""
    gone = [n for n in CONTENT if n not in tests] + [p for p in MEASURING if p not in programs]
    used = {part: {p for t, ps in tests.items() if (t in CONTENT) == (part == "content") for p in ps & programs} for part in ("content", "tests")}
    used["content"] |= programs & set(MEASURING)
    used["tests"] |= programs - used["content"]
    return used, gone


def main(argv):
    if len(argv) != 3 or argv[1] not in ("content", "tests") or argv[2] not in ("programs", "ctest"):
        sys.exit(__doc__)
    build, part, what = argv
    programs = set(open(os.path.join(build, "programs.txt")).read().split())
    used, gone = split(tests_of(build), programs)
    if gone:
        sys.exit(f"FAILED: tools/test_part.py names what the host build no longer has: {', '.join(gone)}")
    print(" ".join(sorted(used[part])) if what == "programs" else ("-R" if part == "content" else "-E") + f" ^({'|'.join(CONTENT)})$")


if __name__ == "__main__":
    main(sys.argv[1:])
