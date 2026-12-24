#!/usr/bin/env python3
"""The host checks in parts, so CI builds and runs them on several machines at once (check_all.sh --part, ci.yml's T1).

    tools/test_part.py BUILD_DIR content|tests|sounds programs   the programs that part has to build
    tools/test_part.py BUILD_DIR content|tests ctest      the ctest arguments that run its tests

content  the tests named in CONTENT, check_all.sh's steps on the presets, kits, packs and pages, and the measuring of every sound when one could have moved
tests    every other test: a new test or program is here without being named, so the two always make the whole
sounds   no test: what the measuring alone builds (check_all.sh --part measure)

CONTENT evens the two out: tests that build with flags of their own or build little that the measuring and the others there don't, and the tests that
read the card's made files, which the steps make. Two jobs since 2026-12-24: four took 1 to 2 minutes less and cost 4 to 6 more, as each compiles much
of the same. The times are the T1 jobs' own; when they drift more than 2 minutes apart, move a name. Content is the longer one when it measures.
"""
import os, re, sys

CONTENT = ["app", "audio", "audio_golden", "audio_golden_fw", "bank_preset", "chord_sound", "engine_exact", "fuzz_midi", "fuzz_project", "input_queue",
           "lane_edges", "lcd", "long_play", "mid_picture", "mix_pages", "mover_lanes", "performers", "play_race", "pool_peaks", "project_file_v10",
           "round", "song_change", "starter_level", "storage", "take", "text_fit", "theatre", "undo_sweep"]
MEASURING = ["bake_banks", "card_kit", "preset_lab"]   # what measure_sounds runs: a program one of its tools starts is named here
STEPS = MEASURING + ["phrase_card", "web_state"]   # what the steps after the tests run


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
    gone = [n for n in CONTENT if n not in tests] + [p for p in STEPS if p not in programs]
    used = {"content": {p for t in CONTENT for p in tests.get(t, set()) & programs} | programs & set(STEPS), "sounds": programs & set(MEASURING)}
    used["tests"] = {p for t, ps in tests.items() if t not in CONTENT for p in ps & programs} | programs - used["content"]
    return used, gone


def main(argv):
    if len(argv) != 3 or argv[1] not in ("content", "tests", "sounds") or argv[2] not in ("programs", "ctest"):
        sys.exit(__doc__)
    build, part, what = argv
    programs = set(open(os.path.join(build, "programs.txt")).read().split())
    used, gone = split(tests_of(build), programs)
    if gone:
        sys.exit(f"FAILED: tools/test_part.py names what the host build no longer has: {', '.join(gone)}")
    print(" ".join(sorted(used[part])) if what == "programs" else ("-R" if part == "content" else "-E") + f" ^({'|'.join(CONTENT)})$")

if __name__ == "__main__":
    main(sys.argv[1:])
