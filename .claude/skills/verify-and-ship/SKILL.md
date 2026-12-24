---
name: verify-and-ship
description: Build, test, goldens, CI tiers and merging in this repo. Use when building, testing, regenerating a golden, reading a red check, or getting a change merged.
---

# verify-and-ship

## Overview

The one feedback loop every change passes through in Nemesis. The repo's whole safety
net is `tools/check_all.sh` plus the golden screen gate — this skill is how to run
them, read them, and ship. Canonical process doc: `docs/WORKFLOW.md`.

## The loop (inner → outer)

1. **Edit.** Smallest change that advances one concern.
2. **Build + host tests** (seconds–minutes, your inner loop). First, on a fresh machine: `apt-get install -y ccache qemu-system-arm` (after
   `apt-get update`). What was compiled once in a folder is then not compiled again.
   ```sh
   cmake -S tests -B tests/build && cmake --build tests/build -j
   ctest --test-dir tests/build --output-on-failure
   ```
3. **The gate**, what a pull request waits for (a minute and a half once compiled; the first compile takes some minutes more, so run it in the background):
   ```sh
   tools/check_all.sh --quick     # the host tests that share one build of the firmware, and the content's data
   ```
   Working on a staged option, a scene or a preset's level? Run the test that is about it too (the gate adds one whose source you edited): `REST` in
   `tools/test_part.py` names what the gate leaves to `main`, and `tools/check_all.sh --part rest` is all of it.
4. **ARM gate** (any firmware code; 5.5 min the first time on 4 cores: it fetches 600 MB, builds twice and counts both; after that the compile and about 2 min):
   ```sh
   tools/arm_check.py --seed      # CI's ARM job with CI's gcc: memory, QEMU counts, ITCM; re-seeds your ledger rows
   ```
   **Full gate** (before a release, `docs/RELEASE.md`): `tools/check_all.sh`, which adds WASM and headless Chrome.
   A step whose toolchain/artifact is absent (no `web/www/drumboy.wasm`, no
   `firmware/build`) **fails** the run; `--allow-skip` accepts a partial run, which is not
   a pass for the target you skipped. Toolchains: `ARM_GNU_ROOT` (firmware; apt's
   `gcc-arm-none-eabi` with `ARM_GNU_ROOT=/usr` works), Emscripten (web). See `docs/BRINGUP.md`.
   **Long random play** (a change to the sequencer, the engines, UNDO, TEMP or a load): `tools/long_play.sh 10` plays everything at random for ten
   minutes under the sanitizers and prints the shortest list of actions for each failure. `ctest -R long_play` is 4 s of it.
5. If red → fix → back to the smallest step that was green. If green → ship.

## The gates (read the CI log, not just the badge)

- **What CI runs.** On a PR: the change detector (a docs-only PR stops there), the gate above, and the ARM link with its memory and QEMU counts when
  an input changed; the WASM build and Chrome only when the PR edits them. On `main`, at most once an hour: all of that, the tests the gate leaves out,
  every sound measured, the staged options, the WASM build and the site in Chrome, each when its inputs haven't passed yet. A red `main` reverts the
  culprit or opens a "main is red" issue; merges wait only while the gate or the ARM job is what's red. Starting `ci.yml` by hand on your branch runs everything there. Don't push just to re-run CI:
  minutes are paid for.
- **A new test joins the gate by itself.** It goes in `REST`, with the reason, only when it needs the firmware compiled its own way or takes over 20 s.
  Before writing one, ask what would have to break for it to fail, and whether a test there already fails then.
- **A check on `main` compares against a fixed base**: the last commit `main` passed on
  (`MAIN_GREEN`) or its own parent (`HEAD^1`), never the moving `origin/main`, or a later merge makes an
  earlier commit's run falsely red. PRs use the base commit their merge ref was built on (`pull_request.base.sha`).
- **Goldens of every kind** (screens, LCD stream, audio renders within stored tolerance, hit
  lists `(tick, lane, vel, rank)`) follow the rule below: unchanged, or regenerated on purpose
  with a manifest line: one new file `docs/manifest/<date>-<topic>.md` per PR (what, why, who
  asked; see its README), so two PRs' lines never conflict. CI fails a golden change
  with no line; the audit deputy reviews every line when a milestone closes.
- **Ledger.** `docs/LEDGER.md` holds a budget per owner per region. A floor not yet met is a
  ratchet: the region may not get worse than `main`. Loosening a budget needs a manifest line.
- **Slice report.** Every PR description states its delta: memory per region, instructions
  per audio block per kernel (ARM build under QEMU `-icount`; host ns are recorded, never
  gated), screen tiles per view, `count-ok` waivers, demo score. No delta, no merge.
- **Two-sided lines.** Kernels rows (±3% by your own step, ±10% in all) and `ITCM hot bytes placed` (±512 B) fail when you are
  *better* than the line too: a line that lags stops gating. Red for "under" or "rose" is not a
  regression; lower or raise the line to the printed figure in the same PR (a tightening, no
  manifest line). Peak rows also have an absolute ceiling (`## Kernel ceilings`): several legal
  +3% PRs can't add up past it; raising one is a loosening. **Write only the
  rows the gate refuses** (`tools/arm_check.py --seed` does), with a `docs/manifest/` entry when one goes up:
  a smaller step is held against main's own count, so it lands on nobody, and a row left alone can't conflict.

## Golden screen gate

`tests/app/golden/*.pgm` pins what every screen state renders. Refactors must keep it
green **with no change to the references**.

- A change that *means* to change pixels (new/edited screen) regenerates them and
  **says so in the PR**:
  ```sh
  DBOY_UPDATE_GOLDEN=1 tests/build/screens_golden_test   # rewrites golden/*.pgm and *.hash
  ```
- Then `git diff` the PGMs so the pixel change is reviewable. Do not regenerate to
  "make it pass" a change that wasn't supposed to move pixels — that hides a bug.

## Gotchas this catches (and one it doesn't)

- **Preset/wavetable data** is regenerated and diffed; if it rewrote `content/`, look
  at `git diff` — your generator inputs changed.
- **FMA:** host tests build with `-mfma` on x86-64 (`tests/CMakeLists.txt`) because the goldens
  and fast-math tolerances assume fused multiply-add, as on Apple Silicon and the M7. A golden
  that moves a few pixels on an x86 build without it is this, not your change.
- **Not caught by `check_all.sh` on macOS:** a missing `<cmath>`/`<math.h>` include
  that only breaks the Linux build. Add includes yourself; confirm on another system.
- **Label shared WAVs.** Name the binary and commit beside any WAV shared for ears. The host renders (`render_song`, `demo_listen`) play the board's engine lanes.

## Firmware / hardware-touching changes

`check_all.sh --quick` (and CI) cannot see the board. For anything under `firmware/src/board`,
`memory/`, `platform/`, the linker script, NVIC/DMA/MPU/clock config or a perf claim:

- Check it against the **Hard Hardware Contract** in `docs/HARDWARE_AUDIT.md` (DMA reach, cache
  alignment, NVIC levels, no I2C/LCD/FatFs in ISRs, flash ceiling) and say so in the PR.
- Prove it at the highest layer that can see it (`docs/BOARD_TESTING.md` § The line); add the board steps as
  a file in `docs/board_checks/` and to the PR.
- If only the board can prove it, **stage it**: a CMake option defaulting OFF, A/B on the board
  (the `NEMDIAG.TXT` `staged` line names the build), and a one-line PR flips the default when its
  check passes. Board macros used by files the host tests also compile (e.g. `Card.cpp`) need an
  `#ifndef` default.
- Perf changes carry a before/after DWT number (`tools/board_bench.py` / DebugHook mailbox);
  name the playbook step used. No board run ⇒ list it under **Not checked (only on the board)**,
  with the exact step to run.

## Shipping

`docs/WORKFLOW.md` has the steps; merge as soon as your checks are green and a named review is in. While `main` is red, one owner (the
integrator, unless the "main is red" issue names another) lands the fix in one PR with `--fix`: don't copy it into yours, retry once main is
green. If a bot says your PR was reverted, fix it and open a new one.
