# AGENTS.md — working in Nemesis

The map for any agent working here. Routing, not content: it points to the one
canonical place for each fact and stays short. Read this first; load a skill or a
`docs/` file when the task needs it.

## What this is

Nemesis is **free firmware for the Randomwaves Drumboy Pro**, plus a web version
that runs the **same C++** in a browser (WASM). A 7-part groovebox: CATHODE synth
voices, a slicing sampler, step sequencer, tracker, song mode, line-in recording,
WAV/stems/MIDI export. Independent project; not made or supported by Randomwaves.

- **Firmware target:** STM32H723ZGT6 (Cortex-M7 @ 550 MHz, FPv5 double FPU, 128 KB
  DTCM, 64 KB ITCM, 320 KB AXI SRAM, 16 MB SDRAM on FMC, SGTL5000 codec).
- **Display:** 5.0" 540×960 IPS, Novatek NT35510-class controller (exact IC unconfirmed), driven
  over a 16-bit **parallel GPIO** bus with no TE line (not FMC, which only the SDRAM uses).
- **Layout:** `firmware/src` (app / audio / dsp / gfx / fx / storage / board),
  `web/` (WASM shell + browser tests), `tests/` (host suites + golden gate),
  `content/` (presets, wavetables), `docs/` (the design record), `tools/`.

## The invariant that shapes everything

**One codebase, two targets.** The browser is the firmware minus the board, compiled
to WASM — never a reimplementation. Param knowledge lives in C++ tables and is
*generated* into `web/www/preset-schema.js` (the check fails if it drifts). When you
add or change behaviour, it must hold on **both** targets. Prototype visual/logic
ideas in the browser (seconds), then confirm on ARM.

## Non-negotiables (what "done" means)

1. **`tools/check_all.sh` passes.** `--quick` = host tests + preset data + schema
   drift (~1 min, what CI runs on push/PR). Full run adds the DSP fork, WASM/headless
   Chrome and the ARM build — run it locally before a release; CI lacks those toolchains.
2. **Golden screen gate stays green.** Any `Ui` change is pinned by
   `tests/app/golden/*.pgm`. A change that *means* to change pixels says so and
   regenerates them (`DBOY_UPDATE_GOLDEN=1`); otherwise references never move.
3. **Builds on Linux, not just macOS.** Include your own `<cmath>`/`<math.h>` etc.;
   `check_all.sh` on macOS will not catch a missing include.
4. **Audio never drops.** Worst-case render budget ≤ 70% of the sample period
   (44.1 kHz: 8,730 cycles = 15.9 µs/sample at 550 MHz). No heap allocation in audio/render
   paths. Board-level rules (DMA reach, cache, NVIC, blocking I/O) are the Hard Hardware
   Contract in `docs/HARDWARE_AUDIT.md`.
5. **Flash headroom is tight (~13 KB on the release image).** Note it in the PR if a
   change moves it.
6. **No direct pushes to `main`.** Branch → PR → review + test → squash merge. Branch
   protection can't be enforced on this plan; it's a rule we keep.

## How we work (the house style)

- **SOLID, applied the way this repo already does it.** The arc is captured in
  `docs/SOLID_AUDIT.md` and executed PR by PR: kill god-objects by **extracting
  cohesive collaborators** (SRP); replace parallel `switch`es with **descriptor
  tables** and polymorphic controllers (OCP); **split fat interfaces** into roles
  (ISP); keep the board behind abstractions so host/web substitute them (DIP). See
  the `solid-refactor` skill.
- **Systems & feedback loops.** Treat the panel, the engine and the two build targets
  as one system with explicit contracts (`ModeController`, `Services` roles,
  `UiFrameState`). Prefer a tight loop that *proves* each step over a big leap:
  characterization test → one small change → green → repeat (strangler pattern).
- **Measure, don't guess.** Performance changes carry a number (DWT cycles/sample).
  "A change with no number does not merge" (`docs/OPTIMIZATION_PLAN.md`). See
  `embedded-perf`.
- **One concern per PR.** Mechanical extraction, behaviour change, and formatting are
  separate commits/PRs so review and the golden gate stay meaningful.
- **Token discipline.** Keep docs and skills as routing with one canonical home per
  fact (point, don't restate). Prefer the smallest context that answers the task.

## Skills (`.claude/skills/*`)

- **verify-and-ship** — the build/test/PR feedback loop end to end.
- **solid-refactor** — the repo's signature decomposition method, test-pinned.
- **embedded-perf** — memory topology, render/audio budgets, the cost model (routes to
  `docs/HARDWARE_AUDIT.md` for silicon facts).
- **viewport-redesign** — the play-first UI research turned into a working method.

## Doc index (canonical homes)

| For… | Read |
|---|---|
| How changes go in | `docs/WORKFLOW.md` |
| The SOLID roadmap + its phases | `docs/SOLID_AUDIT.md` |
| Hardware ground truth, agent contract, profiling playbook | `docs/HARDWARE_AUDIT.md` |
| Perf budgets & the plan | `docs/OPTIMIZATION_PLAN.md`, `docs/DSP_REVIEW.md` |
| What a voice costs | `docs/CATHODE_COST.md` |
| What CI/WASM must prove vs the board; how to test on the board (SD-only, probe) | `docs/BOARD_TESTING.md` |
| Per-feature board checks | `docs/BRINGUP.md` |
| UI concept & plan | `docs/UI_CONCEPT.md`, `docs/FIRMWARE_UI_PLAN.md`, `docs/UX_REVIEW*.md` |
| Outside influences (logue SDK, Mutable Instruments, Anyma Phi, Phazerville, Hydrasynth…) and what each teaches | `docs/INSPIRATION.md` |
| Storage / presets / slices / FX | `docs/STORAGE.md`, `docs/PRESETS_AND_WAVETABLES.md`, `docs/SLICES.md`, `docs/FX_ANALYSIS.md` |
