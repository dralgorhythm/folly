# The tools

Four that every change uses, in this order. Each runs from anywhere in the repository.

| Run | It tells you |
|---|---|
| `python3 tools/run_tests.py tests/build -R NAME` | whether one host test passes, after `cmake --build tests/build` |
| `tools/check_all.sh --text` | whether everything that needs no build holds: 5 seconds |
| `tools/check_all.sh --quick` | whether CI's host jobs will pass |
| `tools/arm_check.py --seed` | whether CI's ARM job will: flash, memory, instructions, start-up. Linux x86-64 only; on a Mac, read CI's |

`tools/merge_pr.py N` merges a green pull request (`docs/WORKFLOW.md`).

The first lines of every other tool say what it does and how to call it. By name:

| Files | For |
|---|---|
| `ci_*`, `main_red.py`, `test_part.py`, `slice_report.py` | CI's own; you never need to run them |
| `*_lint.py`, `check_*.py`, `doc_refs.py`, `feature_sets.py`, `board_checks.py` | single checks, which `check_all.sh` runs |
| `starters.py`, `phrases.py`, `deck.py`, `*_presets.py`, `card_*.py`, `sample_*.py`, `bake_*`, `sound_*.py` | sounds, songs and the card's files: `docs/CHANGING.md` says which for what |
| `gen_*` | tables the firmware compiles, written again from their source |
| `board_cost.py`, `resources.py`, `qemu_kernels.py`, `stack_check.py`, `sample_room.py`, `mem_*.py`, `itcm_cover.py`, `fp_profile.py` | what the processor and memory have left, without a board: `docs/PERFORMANCE.md` |
| `art/`, `fonts/` | painting the places (`tools/art/README.md`) and cutting the screen's fonts |
| `board_script.py`, `board_bench.py`, `board_profile.py` | a real board with a debug probe: `docs/BOARD_TESTING.md` |
| `staged_build.sh`, `boot_check.py` | what waits behind an option that is off; the image started in an emulated core |
| `prs.py` | one preset file: show, check, make |
| `cathode_swap.py`, `factory_prism.py` | the sounds translated from the retired engine, from `content/prism-migrated` to the card and the firmware |
| `long_play.sh` | random play under the sanitizers |
| `make_*`, `pack_image.py`, `squeeze.cpp`, `release_check.py`, `nemesis_share.py`, `zip_same.sh` | a release: `docs/RELEASE.md` |
