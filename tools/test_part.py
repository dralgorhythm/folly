#!/usr/bin/env python3
"""The host checks in two parts: what a pull request waits for, and what main checks once an hour (check_all.sh --part, ci.yml's T1).

    tools/test_part.py BUILD_DIR gate|rest|sounds programs   the programs that part has to build
    tools/test_part.py BUILD_DIR gate|rest ctest             the ctest arguments that run its tests

gate     every test but those in REST: a new test is here without being named
rest     the tests in REST, the programs no test runs (they still have to compile), and the measuring of every sound
sounds   no test: what the measuring alone builds (check_all.sh --part measure)

The gate builds the firmware once. A test that needs the firmware compiled its own way (a staged option on, a sanitizer, other rounding) costs up to 200
more objects, whatever it checks, and one over 20 s holds everybody: those are the two reasons to be in REST. On 2026-12-24, taking 26 tests out
left 587 of 2,146 objects; of the 2,300 pull request runs of the nine days before, 4 failed in one of them and in nothing the gate runs, one of those on purpose.
"""
import os, re, sys

REST = {
    "a staged option on": ["effect_scenes", "finds", "house", "house_edits", "house_keys", "knock_level", "knock_page", "lane_fx_wave", "porch", "ride",
                           "scenes", "screen_budget_house", "session_views", "staged_effects", "yard"],
    "under a sanitizer": ["fuzz_midi", "fuzz_project", "lane_edges", "long_play", "mid_picture", "play_race"],
    "rounds its own way": ["audio_golden", "bank_preset", "engine_exact"],   # (audio_golden_fw holds the same renders to 60 dB in the gate)
    "slow": ["films", "lane_fx"],
}
MEASURING = ["bake_banks", "card_kit", "preset_lab"]   # what measure_sounds runs: a program one of its tools starts is named here
STEPS = MEASURING + ["phrase_card", "web_state"]   # what the gate's steps after the tests run (the measuring programs share its build)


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
    rest = {t for ts in REST.values() for t in ts}
    gone = sorted(rest - set(tests)) + [p for p in STEPS if p not in programs]
    gate = {p for t, ps in tests.items() if t not in rest for p in ps & programs} | programs & set(STEPS)
    return {"gate": gate, "sounds": programs & set(MEASURING), "rest": {p for t in rest for p in tests.get(t, set()) & programs} | programs - gate}, gone


def main(argv):
    if len(argv) != 3 or argv[1] not in ("gate", "rest", "sounds") or argv[2] not in ("programs", "ctest"):
        sys.exit(__doc__)
    build, part, what = argv
    programs = set(open(os.path.join(build, "programs.txt")).read().split())
    used, gone = split(tests_of(build), programs)
    if gone:
        sys.exit(f"FAILED: tools/test_part.py names what the host build no longer has: {', '.join(gone)}")
    if what == "programs":
        print(" ".join(sorted(used[part])))
    else:
        print(("-R" if part == "rest" else "-E") + f" ^({'|'.join(sorted(t for ts in REST.values() for t in ts))})$")


if __name__ == "__main__":
    main(sys.argv[1:])
