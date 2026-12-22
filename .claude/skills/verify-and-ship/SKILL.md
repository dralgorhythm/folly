---
name: verify-and-ship
description: The Nemesis build/test/PR feedback loop. Use when building, running tests, checking a change, regenerating goldens, preparing a PR, or deciding whether something is ready to merge.
---

# verify-and-ship

## Overview

The one feedback loop every change passes through in Nemesis. The repo's whole safety
net is `tools/check_all.sh` plus the golden screen gate — this skill is how to run
them, read them, and ship. Canonical process doc: `docs/WORKFLOW.md`.

## The loop (inner → outer)

1. **Edit.** Smallest change that advances one concern.
2. **Build + host tests** (seconds–minutes, your inner loop):
   ```sh
   cmake -S tests -B tests/build && cmake --build tests/build -j
   ctest --test-dir tests/build --output-on-failure
   ```
3. **Quick gate** (1 min, 4 after a big compile):
   ```sh
   tools/check_all.sh --quick     # host tests + preset files + schema-drift check
   ```
4. **ARM gate** (any firmware code; a fresh container fetches 600 MB and builds twice, about 1 min, then seconds plus the compile):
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

## The redesign's gates (from #119 to #121; read the CI log, not just the badge)

- **What CI runs.** T0 on every push: the change detector, the literal-count lint and the
  manifest check (docs-only PRs stop here). T1 on any C++, test or CMake change: host build
  and **every** host golden suite (screen, LCD pixel stream, audio render, hit list). T2 and T3
  (ARM link + `.map` ratchet, QEMU instruction counts, WASM parity and web tests) run when their
  inputs changed. T4 (Chrome site + every lesson) runs on `main` (on a PR only if it edits `web/test`), once per batch of merges,
  with every tier whose inputs haven't passed yet; a red `main` auto-reverts the culprit or opens
  a "main is red" issue, and merges wait. Run `web/test/site.mjs` locally when you touch `web/`. Don't push just to re-run CI: minutes are paid for.
- **A check on `main` compares against a fixed base**: the pushed commit's own parent
  (`github.event.before` / `HEAD^1`), never the moving `origin/main`, or a later merge makes an
  earlier commit's run falsely red (d5cd663 read N07's new ids as removed). PRs use the base commit their merge ref was built on (`pull_request.base.sha`).
- **Goldens of every kind** (screens, LCD stream, audio renders within stored tolerance, hit
  lists `(tick, lane, vel, rank)`) follow the rule below: unchanged, or regenerated on purpose
  with a manifest line: one new file `docs/manifest/<date>-<topic>.md` per PR (what, why, who
  asked; see its README), so two PRs' lines never conflict. CI fails a golden change
  with no line; the audit deputy reviews every line at wave close.
- **Ledger.** `docs/LEDGER.md` holds a budget per owner per region. A floor not yet met is a
  ratchet: the region may not get worse than `main`. Loosening a budget needs a manifest line.
- **Slice report.** Every PR description states its delta: memory per region, instructions
  per audio block per kernel (ARM build under QEMU `-icount`; host ns are recorded, never
  gated), screen tiles per view, `count-ok` waivers, demo score. No delta, no merge.
- **Two-sided lines.** Kernels rows (±3%) and `ITCM hot bytes placed` (±512 B) fail when you are
  *better* than the line too: a line that lags stops gating. Red for "under" or "rose" is not a
  regression; lower or raise the line to the printed figure in the same PR (a tightening, no
  manifest line). Peak rows also have an absolute ceiling (`## Kernel ceilings`): several legal
  +3% PRs can't add up past it; raising one is a loosening. **Re-seed your own drift:** a PR
  whose change moves any Kernels row by more than 1% re-seeds that row (`tools/arm_check.py --seed`), either
  way; a `docs/manifest/` entry only when the row goes up. The drift never lands on the next PR.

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
- **Label shared WAVs.** Name the binary and commit beside any WAV shared for ears (AGENTS house style).

## Firmware / hardware-touching changes

`check_all.sh --quick` (and CI) cannot see the board. For anything under `firmware/src/board`,
`memory/`, `platform/`, the linker script, NVIC/DMA/MPU/clock config or a perf claim:

- Check it against the **Hard Hardware Contract** in `docs/HARDWARE_AUDIT.md` (DMA reach, cache
  alignment, NVIC levels, no I2C/LCD/FatFs in ISRs, flash ceiling) and say so in the PR.
- Prove it at the highest layer that can see it (`docs/BOARD_TESTING.md` § The line); add the board steps to
  its **Open board checks** table and the PR.
- If only the board can prove it, **stage it**: a CMake option defaulting OFF, A/B on the board
  (the `NEMDIAG.TXT` `staged` line names the build), and a one-line PR flips the default when its
  row passes. Board macros used by files the host tests also compile (e.g. `Card.cpp`) need an
  `#ifndef` default.
- Perf changes carry a before/after DWT number (`tools/board_bench.py` / DebugHook mailbox);
  name the playbook step used. No board run ⇒ list it under **Not checked (only on the board)**,
  with the exact step to run.

## Shipping (from `docs/WORKFLOW.md`)

1. Branch from fresh `main`: `git switch main && git pull && git switch -c <kind>/<name>`
   (`kind` ∈ feature|fix|docs|workflow).
2. Commit in self-contained steps; first line summarizes; say *why*.
3. Run the gates above; the PR states the memory and instruction delta `arm_check.py` prints.
4. Open the PR and fill the template.
5. If the issue names a reviewer, get that review; otherwise green CI is the review.
6. Merge with `tools/merge_pr.py N` only, as soon as the PR's own checks are green. Don't rebase
   or rerun because `main` moved: only a conflict, or a refusal that names what breaks, needs a merge of `main`. It refuses while `main`
   is red: one owner (the integrator, unless the "main is red" issue names another) lands the fix
   in one PR with `--fix`; don't copy the fix into your own PR, just retry once main is green. If your PR is reverted on `main` (a bot comment says so),
   fix it and open a new PR. Merge `main` in only on a conflict or a changed contract you depend
   on, never "to be safe". One commit per PR on `main`. Never push to `main` directly.
   Subscribe to PR activity only on your own PR: a PR's events go to one session, so subscribing
   to another stream's PR cuts its author off from CI (AGENTS rule 6). Read others' PRs with `gh api`.

## Feedback loop

1. Make the smallest change for one concern.
2. Validate at the cheapest level that can fail it (host test → quick → full).
3. If red, shrink the change until green, then re-expand.
4. Repeat until the right-sized gate is green and the golden references are either
   untouched or deliberately, visibly regenerated.
