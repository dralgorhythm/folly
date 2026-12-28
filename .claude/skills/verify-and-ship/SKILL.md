---
name: verify-and-ship
description: Build, test, goldens, CI tiers and merging in this repo. Use when building, testing, regenerating a golden, reading a red check, or getting a change merged.
---

# verify-and-ship

How a change goes in: `docs/WORKFLOW.md`. Set-up on a new machine, and which test proves which change: `docs/CHANGING.md`.

## The loop, from fast to slow

1. **One test** (seconds once compiled): the recipe is in `docs/CHANGING.md`. `-j` takes a number: bare, it starts hundreds of compilers and runs out of memory.
2. **The gate**, what a pull request waits for (a minute and a half once compiled; the first compile takes some minutes, so run it in the background):
   ```sh
   tools/check_all.sh --quick     # the host tests that share one build of the firmware, and the content's data
   tools/check_all.sh --text      # only what needs no build: 5 seconds
   ```
   A changed preset, kit or sample adds three minutes: every sound is measured, and `tools/sound_places.py gen` rewrites the places that moved.
   What the gate leaves to `main` is `REST` in `tools/test_part.py`; `tools/check_all.sh --part rest` runs it. Changing a staged option or a scene? Run the test about it too.
3. **ARM gate**, for any firmware code (5.5 minutes the first time on 4 cores; then the compile and about 2 minutes):
   ```sh
   tools/arm_check.py --seed      # CI's ARM job with CI's compiler: memory, instruction counts, ITCM; writes the ledger rows you moved
   ```
4. **Everything** (before a release, `docs/RELEASE.md`): `tools/check_all.sh`, which adds the WASM build and headless Chrome. A step whose toolchain is missing
   **fails** the run; `--allow-skip` accepts a partial run, which is not a pass for the target you skipped.

**Long random play**, for a change to the sequencer, the engines, UNDO, TEMP or a load: `tools/long_play.sh 10` plays at random for ten
minutes under the sanitizers and prints the shortest list of actions for each failure. The test `long_play` is a minute of it.

## What CI checks

- **On a pull request:** the gate, and the ARM build with its memory and instruction counts when an input changed; the WASM build and Chrome only when the change edits them. A docs-only change stops after the text checks.
- **On `main`, after every merge:** the same, and the tests the gate leaves out, the staged options, and the site in Chrome. Once a night, everything, with every sound measured afresh.
- **A red `main`** opens a "main is red" issue that names the commit; merges wait while the gate or the ARM job is what's red. One owner puts it right (the integrator, unless the issue
  names another): run the failed jobs again once; failed twice, mend it or revert that commit, in one pull request merged with `--fix`. Everybody else just retries the merge later.
- Starting `ci.yml` by hand on your branch runs everything there.
- **A new test joins the gate by itself.** It goes in `REST`, with the reason, only when it needs the firmware compiled its own way or takes over 20 s.
  Before writing one, ask what would have to break for it to fail, and whether a test there already fails then.
- **A check on `main` compares against a fixed base:** the commit before it, or for memory and the songs' cost main's last run that passed; never the moving `origin/main`.

## A red ARM job

`tools/arm_check.py` gives the same lines here; `--seed` also writes the rows that got dearer, so look without it first. The limits are rows of `docs/LEDGER.md`; a looser one has its reason in the pull request.

| It says | It means | Do |
|---|---|---|
| `FAIL <kernel>: N instructions per block` | your step makes it over 3% dearer, or takes it past 10% over its row | make it cheaper, or let `--seed` write the row, and say what it buys |
| `over its absolute ceiling` | a peak that would drop sound with the rest of a full mix | make it cheaper; `--seed` doesn't raise a ceiling. A higher one has its reason in the pull request, and the owner of the `queue` issue hears of it first |
| `grew N B, more than its N B per PR` | too much of one memory in one pull request | split it, or take room back in the same one |
| `under its floor` | the region's free part is spoken for | free as much as you add: `docs/PERFORMANCE.md`, "Where flash can still come from" |
| `ITCMRAM: ... more than gen_itcm.py's budget`, or `itcm_functions.ld names X` | the list grew, or a function in it was renamed or inlined | write the new name (`nm` the ELF), or make the list again: `tools/board_cost.py BUILD --itcm` |
| `FAIL stack` | the deepest page over the deepest block leaves under 3 KB | put the big local in `gfx/WaveScratch.h` or a short scope |
| `FAIL samples' room` | the heap at start-up took more SDRAM | `tools/sample_room.py ELF --spends` names who |
| `FAIL packed ...`, `an interrupt` | code or a table an interrupt reaches lies in what is unpacked to SDRAM | take its file out of the packed list that names it (`firmware/platform/packed_*.ld`), or do what the line itself says |

## Goldens

`tests/app/golden/*.png` holds what every screen draws. The LCD stream, the audio renders and the hit lists have goldens too. A refactor leaves them all unchanged. A change that means to move one writes it again:

```sh
DBOY_UPDATE_GOLDEN=1 tests/build/screens_golden_test   # writes the .png and .hash files that changed
```

Look at the changed PNGs, and give the reason in the pull request. Never regenerate to make a check pass: a picture you didn't mean to change is a bug.

**The manual's pictures** are drawn from the same screens and can go stale when one changes. That fails nothing until a release, when they are drawn again (`docs/RELEASE.md`).

## Gotchas

- **Preset and wavetable data** is made again and compared. If a check rewrote `content/`, your generator's inputs changed: look at `git diff`.
- **Rounding:** host programs round `a*b+c` twice (`-ffp-contract=off`), as the browser does. The board fuses the two: `audio_golden_fused`, on `main`, holds that sound to the same goldens at 60 dB, and a curve
  on a screen may differ from the board's by a few pixels.
- **A WAV shared for ears** names the binary and commit that made it.

## What only the board can prove

No check here sees the board. For `firmware/src/board`, `memory/`, `platform/`, the linker script, interrupts, DMA, MPU, clocks or a claim about speed:

- Check it against the **Hard Hardware Contract** in `docs/HARDWARE_AUDIT.md`, and say so in the pull request.
- **Stage it if only the board can prove it** (what a host or emulator test can show, prove there): a CMake option, default OFF, with a file in `docs/board_checks/`. A one-line pull request turns it on when its check passes (`docs/BOARD_TESTING.md`).
  A board macro in a file the host tests also compile (`Card.cpp`) needs an `#ifndef` default.
- A claim about speed carries a DWT number from the board before and after (`tools/board_bench.py`). Without a board run, say in the pull request what is unproven, with the exact step to run.
