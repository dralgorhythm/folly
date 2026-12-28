#!/usr/bin/env python3
"""The host checks in parts: what a pull request waits for, and what main checks after it (check_all.sh --part).

    tools/test_part.py BUILD_DIR PART programs   the programs that part has to build
    tools/test_part.py BUILD_DIR PART ctest      the ctest arguments that run its tests

gate     every test but the rest's. One of the rest's joins when CHANGED, the paths a change touches, has its source.
         The rest's own files are compiled too, not linked or run
gate-1   and gate-2: the gate in two halves, each on a machine of its own in CI. The first has what is no test besides
rest     the tests in REST, those that turn a staged option on (tests/CMakeLists.txt marks them), the programs no test
         runs (they must compile), and the measuring of every sound
sounds   no test: what the measuring builds (check_all.sh --part measure)

A test belongs in the rest when it needs the firmware compiled its own way (up to 200 more objects) or takes over 20 s.
"""
import os, re, sys

REST = {
    "under a sanitizer": ["fuzz_midi", "fuzz_project", "lane_edges", "long_play", "mid_picture", "play_race", "world_pages"],
    "compiled for half the rate": ["bank_preset"],
    "rounded as the board rounds": ["audio_golden_fused"],
    "slow": ["films", "lane_fx", "temp_landing"],
}
# what measure_sounds runs: name a program that one of its tools starts here
MEASURING = ["bake_banks", "card_kit", "preset_lab"]
STEPS = MEASURING + ["phrase_card", "web_state"]  # what the gate's steps after the tests run


# tests whose files don't carry their name
FILES = {"audio_golden_fused": "test_audio_golden", "play_race": "test_race", "films": "film"}


def edited(paths, rest):
    """The tests of the rest whose own source is among these paths."""
    stems = {re.sub(r"\.cpp$", "", os.path.basename(p)) for p in paths if p.startswith("tests/")}
    return {t for t in rest if stems & {f"test_{t}", t, FILES.get(t)}}


def tests_of(build):
    """{test: the programs of this build its command names}, from the files ctest reads, before anything is built."""
    out = {}
    for d in (build, os.path.join(build, "play")):
        for line in open(os.path.join(d, "CTestTestfile.cmake")):
            # [=[name]=], and "name" since CMake 4.5
            m = re.match(r'add_test\((?:\[=*\[|")(.+?)(?:\]=*\]|") (.*)\)$', line)
            if m:
                out[m[1]] = {os.path.basename(p) for p in re.findall(r'"([^"]+)"', m[2])}
    return out


def own_files(build, programs):
    """The object files these programs have of their own, not the firmware's: Ninja can build one by name. Without
    Ninja, none."""
    at, out = os.path.join(build, "build.ninja"), {}
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    for m in re.finditer(r"^build (\S*CMakeFiles/([^/]+)\.dir/\S+\.o): \S+ (\S+)", open(at).read() if os.path.exists(at) else "", re.M):
        src = os.path.relpath(os.path.join(build, m[3]), root)
        if m[2] in programs and not src.startswith(("firmware/", "tests/fx/NoAmp")):
            out.setdefault(src, m[1])  # compiled once is enough
    return set(out.values())


def rest_of(tests, staged):
    return {t for ts in REST.values() for t in ts} | {t for t, ps in tests.items() if ps & staged}


def split(tests, programs, rest, also=frozenset()):
    """({part: programs to build}, the tests or programs named here that are gone). also: tests of the rest the gate
    takes this time."""
    gone = sorted(rest - set(tests)) + [p for p in STEPS if p not in programs]
    gate = {p for t, ps in tests.items() if t not in rest - also for p in ps & programs} | programs & set(STEPS)
    return {"gate": gate, "sounds": programs & set(MEASURING), "rest": {p for t in rest for p in tests.get(t, set()) & programs} | programs - gate | programs & set(MEASURING)}, gone


def half(tests, programs, n):
    """Every second of these tests, by program: two tests of one program stay together, and it is built once."""
    by = sorted({min(ps & programs, default=t) for t, ps in tests.items()})[n - 1 :: 2]
    return {t: ps for t, ps in tests.items() if min(ps & programs, default=t) in by}


def main(argv):
    if len(argv) != 3 or argv[1] not in ("gate", "gate-1", "gate-2", "rest", "sounds") or argv[2] not in ("programs", "ctest"):
        sys.exit(__doc__)
    build, part, what = argv
    part, _, n = part.partition("-")
    lines = [l.split() for l in open(os.path.join(build, "programs.txt"))]
    programs, tests = {l[0] for l in lines}, tests_of(build)
    rest = rest_of(tests, {l[0] for l in lines if l[1:]})
    also = edited(os.environ.get("CHANGED", "").split(), rest) if part == "gate" else set()
    used, gone = split(tests, programs, rest, also)
    if gone:
        sys.exit(f"FAILED: tools/test_part.py names what the host build no longer has: {', '.join(gone)}")
    others = programs - used[part]
    if n:
        mine = half({t: ps for t, ps in tests.items() if t not in rest - also}, programs, int(n))
        used["gate"] = {p for ps in mine.values() for p in ps & programs} | (set(STEPS) if n == "1" else {"bake_banks"})
    if what == "programs":
        print(" ".join(sorted(used[part] | (own_files(build, others) if part == "gate" and n != "2" else set()))))
    elif n:
        print(f"-R ^({'|'.join(sorted(mine))})$")
    else:
        print(("-R" if part == "rest" else "-E") + f" ^({'|'.join(sorted(rest - also))})$")


if __name__ == "__main__":
    main(sys.argv[1:])
