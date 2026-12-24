#!/usr/bin/env python3
"""The host checks in two parts: what a pull request waits for, and what main checks once an hour (check_all.sh --part, ci.yml's T1).

    tools/test_part.py BUILD_DIR gate|rest|sounds programs   the programs that part has to build
    tools/test_part.py BUILD_DIR gate|rest ctest             the ctest arguments that run its tests

gate     every test but those in REST: a new test is here without being named. One in REST joins it when CHANGED, the paths a change touches, has its source
rest     the tests in REST, the programs no test runs (they still have to compile), and the measuring of every sound
sounds   no test: what the measuring alone builds (check_all.sh --part measure)

The gate builds the firmware once. A test that needs the firmware compiled its own way (a staged option on, a sanitizer) costs up to 200
more objects, whatever it checks, and one over 20 s holds everybody: those are the two reasons to be in REST. On 2026-12-24, taking 24 tests out
left 718 of 2,146 objects; of the 2,300 pull request runs of the nine days before, 3 failed in one of them and in nothing the gate runs.
"""
import os, re, sys

REST = {
    "a staged option on": ["effect_scenes", "finds", "house", "house_edits", "house_hands", "house_keys", "knock_level", "knock_page", "lane_fx_wave", "porch", "ride",
                           "scenes", "screen_budget_house", "session_views", "staged_effects", "yard"],
    "under a sanitizer": ["fuzz_midi", "fuzz_project", "lane_edges", "long_play", "mid_picture", "play_race"],
    "compiled for half the rate": ["bank_preset"],
    "slow": ["films", "lane_fx"],
}
MEASURING = ["bake_banks", "card_kit", "preset_lab"]   # what measure_sounds runs: a program one of its tools starts is named here
STEPS = MEASURING + ["phrase_card", "web_state"]   # what the gate's steps after the tests run (the measuring programs share its build)


# the tests here whose files don't carry their name: a pull request that edits a test runs it
FILES = {"play_race": "test_race", "screen_budget_house": "test_screen_budget", "films": "film"}


def edited(paths):
    """The tests in REST whose own source is among these paths: the gate takes them too."""
    stems = {re.sub(r"\.cpp$", "", os.path.basename(p)) for p in paths if p.startswith("tests/")}
    return {t for ts in REST.values() for t in ts if stems & {f"test_{t}", t, FILES.get(t)}}


def tests_of(build):
    """{test: the programs of this build its command names}, from the files ctest reads (they are there before anything is built)."""
    out = {}
    for d in (build, os.path.join(build, "play")):
        for line in open(os.path.join(d, "CTestTestfile.cmake")):
            m = re.match(r'add_test\((?:\[=*\[|")(.+?)(?:\]=*\]|") (.*)\)$', line)   # [=[name]=], and "name" since CMake 4.5
            if m:
                out[m[1]] = {os.path.basename(p) for p in re.findall(r'"([^"]+)"', m[2])}
    return out


def split(tests, programs, also=frozenset()):
    """({part: programs to build}, the tests or programs named here that are gone). also: tests of REST the gate takes this time."""
    rest = {t for ts in REST.values() for t in ts}
    gone = sorted(rest - set(tests)) + [p for p in STEPS if p not in programs]
    gate = {p for t, ps in tests.items() if t not in rest - also for p in ps & programs} | programs & set(STEPS)
    return {"gate": gate, "sounds": programs & set(MEASURING), "rest": {p for t in rest for p in tests.get(t, set()) & programs} | programs - gate | programs & set(MEASURING)}, gone


def main(argv):
    if len(argv) != 3 or argv[1] not in ("gate", "rest", "sounds") or argv[2] not in ("programs", "ctest"):
        sys.exit(__doc__)
    build, part, what = argv
    programs = set(open(os.path.join(build, "programs.txt")).read().split())
    also = edited(os.environ.get("CHANGED", "").split()) if part == "gate" else set()
    used, gone = split(tests_of(build), programs, also)
    if gone:
        sys.exit(f"FAILED: tools/test_part.py names what the host build no longer has: {', '.join(gone)}")
    if what == "programs":
        print(" ".join(sorted(used[part])))
    else:
        print(("-R" if part == "rest" else "-E") + f" ^({'|'.join(sorted({t for ts in REST.values() for t in ts} - also))})$")


if __name__ == "__main__":
    main(sys.argv[1:])
