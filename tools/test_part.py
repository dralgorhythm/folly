#!/usr/bin/env python3
"""The host checks in parts, so CI builds and runs them on several machines at once (check_all.sh --part, ci.yml's T1).

    tools/test_part.py BUILD_DIR content|audio|tests|sounds programs   the programs that part has to build
    tools/test_part.py BUILD_DIR content|audio|tests ctest      the ctest arguments that run its tests

content  check_all.sh's steps on the presets, kits, packs and pages, and the tests named in CONTENT
audio    the tests named in AUDIO, and the measuring of the engine presets, the presets' levels and the packs, when a change could move a sound
tests    every other test: a new test or program is here without being named, so the three always make the whole
sounds   no test: the measuring that is left, each sound's place and the kits (check_all.sh), when a change could move one (ci_changes.py)

CONTENT and AUDIO even them out. CONTENT: tests that run long and build little that the steps and the others there don't, and the tests that read
the card's made files, which the steps make. AUDIO: tests that build with flags of their own, or run long on what the sound benches are built from
anyway. The times are the T1 jobs' own; when they drift more than a minute apart, move a name.
"""
import os, re, sys

CONTENT = ["fuzz_midi", "fuzz_project", "lane_edges", "long_play", "mid_picture", "play_race", "pool_peaks", "project_file_v10", "storage", "take", "text_fit", "undo_sweep"]
AUDIO = ["app", "audio", "audio_golden", "audio_golden_fw", "bank_preset", "chord_sound", "engine_exact", "films", "input_queue", "lcd", "mix_pages",
         "mover_lanes", "performers", "round", "scenes", "song_change", "starter_level", "theatre"]
MEASURING = ["bake_banks", "card_kit", "preset_lab"]   # what measure_sounds runs: a program one of its tools starts is named here
STEPS = MEASURING + ["phrase_card", "web_state"]   # what the steps after the tests run
NAMED = {"content": CONTENT, "audio": AUDIO}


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
    assert not set(CONTENT) & set(AUDIO), "a test is in one part"
    gone = [n for names in NAMED.values() for n in names if n not in tests] + [p for p in STEPS if p not in programs]
    used = {part: {p for t in names for p in tests.get(t, set()) & programs} for part, names in NAMED.items()}
    used["sounds"] = programs & set(MEASURING)
    used["audio"] |= used["sounds"]
    used["content"] |= programs & set(STEPS)
    named = {t for names in NAMED.values() for t in names}
    used["tests"] = {p for t, ps in tests.items() if t not in named for p in ps & programs} | programs - used["content"] - used["audio"]
    return used, gone


def main(argv):
    if len(argv) != 3 or argv[1] not in ("content", "audio", "tests", "sounds") or argv[2] not in ("programs", "ctest"):
        sys.exit(__doc__)
    build, part, what = argv
    programs = set(open(os.path.join(build, "programs.txt")).read().split())
    used, gone = split(tests_of(build), programs)
    if gone:
        sys.exit(f"FAILED: tools/test_part.py names what the host build no longer has: {', '.join(gone)}")
    print(" ".join(sorted(used[part])) if what == "programs" else ("-R" if part in NAMED else "-E") + f" ^({'|'.join(NAMED.get(part) or CONTENT + AUDIO)})$")


if __name__ == "__main__":
    main(sys.argv[1:])
