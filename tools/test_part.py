#!/usr/bin/env python3
"""The host checks in two parts: what a pull request waits for, and what main checks once an hour (check_all.sh --part, ci.yml's T1).

    tools/test_part.py BUILD_DIR gate|rest|sounds programs   the programs that part has to build
    tools/test_part.py BUILD_DIR gate|rest ctest             the ctest arguments that run its tests

gate     every test but the rest's: a new test is here without being named. One of the rest's joins it when CHANGED, the paths a change touches, has its source.
         The rest's own files are compiled too, not linked or run: a field #1950 renamed broke one, and only main's run said so
rest     the tests in REST and those that turn a staged option on (tests/CMakeLists.txt marks them, so an option that is switched on brings its tests to the gate), the programs no test runs (they still have to compile), and the measuring of every sound
sounds   no test: what the measuring alone builds (check_all.sh --part measure)

The gate builds the firmware once. A test that needs the firmware compiled its own way (a staged option on, a sanitizer) costs up to 200
more objects, whatever it checks, and one over 20 s holds everybody: those are the two reasons to be in the rest. On 2026-12-24, taking 24 tests out
left 718 of 2,146 objects; of the 2,300 pull request runs of the nine days before, 3 failed in one of them and in nothing the gate runs.
"""
import os, re, sys

REST = {
    "under a sanitizer": ["fuzz_midi", "fuzz_project", "lane_edges", "long_play", "mid_picture", "play_race", "world_pages"],
    "compiled for half the rate": ["bank_preset"],
    "rounded as the board rounds": ["audio_golden_fused"],
    "slow": ["films", "lane_fx", "temp_landing"],
}
MEASURING = ["bake_banks", "card_kit", "preset_lab"]   # what measure_sounds runs: a program one of its tools starts is named here
STEPS = MEASURING + ["phrase_card", "web_state"]   # what the gate's steps after the tests run (the measuring programs share its build)


# the tests here whose files don't carry their name: a pull request that edits a test runs it
FILES = {"audio_golden_fused": "test_audio_golden", "play_race": "test_race", "films": "film"}


def edited(paths, rest):
    """The tests of the rest whose own source is among these paths: the gate takes them too."""
    stems = {re.sub(r"\.cpp$", "", os.path.basename(p)) for p in paths if p.startswith("tests/")}
    return {t for t in rest if stems & {f"test_{t}", t, FILES.get(t)}}


def tests_of(build):
    """{test: the programs of this build its command names}, from the files ctest reads (they are there before anything is built)."""
    out = {}
    for d in (build, os.path.join(build, "play")):
        for line in open(os.path.join(d, "CTestTestfile.cmake")):
            m = re.match(r'add_test\((?:\[=*\[|")(.+?)(?:\]=*\]|") (.*)\)$', line)   # [=[name]=], and "name" since CMake 4.5
            if m:
                out[m[1]] = {os.path.basename(p) for p in re.findall(r'"([^"]+)"', m[2])}
    return out


def own_files(build, programs):
    """The object files these programs have of their own, no firmware: with Ninja one can be asked for by name. Without it, none."""
    at, out = os.path.join(build, "build.ninja"), {}
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    for m in re.finditer(r"^build (\S*CMakeFiles/([^/]+)\.dir/\S+\.o): \S+ (\S+)", open(at).read() if os.path.exists(at) else "", re.M):
        src = os.path.relpath(os.path.join(build, m[3]), root)
        if m[2] in programs and not src.startswith(("firmware/", "tests/fx/NoAmp")):
            out.setdefault(src, m[1])   # (one source in several programs: once is enough to see that it compiles)
    return set(out.values())


def rest_of(tests, staged):
    return {t for ts in REST.values() for t in ts} | {t for t, ps in tests.items() if ps & staged}


def split(tests, programs, rest, also=frozenset()):
    """({part: programs to build}, the tests or programs named here that are gone). also: tests of the rest the gate takes this time."""
    gone = sorted(rest - set(tests)) + [p for p in STEPS if p not in programs]
    gate = {p for t, ps in tests.items() if t not in rest - also for p in ps & programs} | programs & set(STEPS)
    return {"gate": gate, "sounds": programs & set(MEASURING), "rest": {p for t in rest for p in tests.get(t, set()) & programs} | programs - gate | programs & set(MEASURING)}, gone


def main(argv):
    if len(argv) != 3 or argv[1] not in ("gate", "rest", "sounds") or argv[2] not in ("programs", "ctest"):
        sys.exit(__doc__)
    build, part, what = argv
    lines = [l.split() for l in open(os.path.join(build, "programs.txt"))]
    programs, tests = {l[0] for l in lines}, tests_of(build)
    rest = rest_of(tests, {l[0] for l in lines if l[1:]})
    also = edited(os.environ.get("CHANGED", "").split(), rest) if part == "gate" else set()
    used, gone = split(tests, programs, rest, also)
    if gone:
        sys.exit(f"FAILED: tools/test_part.py names what the host build no longer has: {', '.join(gone)}")
    if what == "programs":
        print(" ".join(sorted(used[part] | (own_files(build, programs - used[part]) if part == "gate" else set()))))
    else:
        print(("-R" if part == "rest" else "-E") + f" ^({'|'.join(sorted(rest - also))})$")


if __name__ == "__main__":
    main(sys.argv[1:])
