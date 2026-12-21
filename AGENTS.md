# AGENTS.md — working in Nemesis

The map for any agent working here. Routing, not content: it points to the one
canonical place for each fact and stays short. Read this first; load a skill or a
`docs/` file when the task needs it.

## What this is

Nemesis is **free firmware for the Randomwaves Drumboy Pro**, plus a web version
that runs the **same C++** in a browser (WASM). Today a 7-part groovebox (being redesigned, below): CATHODE synth
voices, a slicing sampler, step sequencer, tracker, song mode, line-in recording,
WAV/stems/MIDI export. Independent project; not made or supported by Randomwaves.

- **Firmware target:** STM32H723ZGT6 (Cortex-M7 @ 550 MHz, FPv5 double FPU, 128 KB
  DTCM, 64 KB ITCM, 320 KB AXI SRAM, 16 MB SDRAM on FMC, SGTL5000 codec).
- **Display:** 5.0" 540×960 IPS, Novatek NT35510-class controller (exact IC unconfirmed), driven
  over a 16-bit **parallel GPIO** bus with no TE line (not FMC, which only the SDRAM uses).
- **I/O, the hardware reality:** data reaches the device by exactly two paths: the **SD card**
  (offline: carried to a computer by hand) and **MIDI in/out** (the jacks, USART1/USART6; a
  computer needs a MIDI interface). **USB-C is power only**: no data, no flashing, no debug.
  Everything else is signal or controls: audio out, line in, sync out (PA11/PA12, a clock
  pulse), keys, encoders, screen. SWD (J3) is a development probe, not a user path.
  Canonical: `docs/HARDWARE_AUDIT.md` (Misc row), `docs/BOARD_TESTING.md`.
- **Layout:** `firmware/src` (app / audio / dsp / gfx / fx / storage / board),
  `web/` (WASM shell + browser tests), `tests/` (host suites + golden gate),
  `content/` (presets, wavetables), `docs/` (the design record), `tools/`.

## The invariant that shapes everything

**One codebase, two targets.** The browser is the firmware minus the board, compiled
to WASM — never a reimplementation. When you add or change behaviour, it must hold on
**both** targets. Prototype visual/logic ideas in the browser (seconds), then confirm on ARM.

**The web build is a test and demo target, not a product surface: it runs the engine, it
does not reach the device.** The instrument is the device plus its SD card, and a computer
reaches the device only through the card or MIDI (I/O above). Every job's home is the table in
`research/instrument-design.md` section 17: device, card, or repo script. A feature that moves
data between a computer and the board names its path and works over it: a page that "loads
into", "syncs with" or "edits" the device assumes a link that does not exist. A plan or PR that
hands a job to the web or any off-device companion, or ports an inherited page or feature
forward, needs Jordan's explicit call as its own decision, never as the other half of a device
decision. Web-only features never count toward the finish line, which is the board. Every
design section, issue and PR that touches I/O states its path (the PR template asks).
Inherited is not chosen.

## Non-negotiables (what "done" means)

1. **`tools/check_all.sh` passes.** `--quick` = host tests + preset data
   (~1 min). Full run adds the DSP fork, WASM/headless Chrome and the ARM build, and
   fails if a step is skipped (`--allow-skip` to accept a partial run). CI
   (`.github/workflows/ci.yml`) runs `--quick`, the ARM build and the WASM build + web tests
   on every PR, and headless Chrome on main once per batch of merges; only the DSP fork check (needs the private
   `ref/upstream`) stays local.
2. **Golden screen gate stays green.** Any `Ui` change is pinned by
   `tests/app/golden/*.pgm`. A change that *means* to change pixels says so and
   regenerates them (`DBOY_UPDATE_GOLDEN=1`); otherwise references never move.
3. **Builds on Linux, not just macOS.** Include your own `<cmath>`/`<math.h>` etc.;
   `check_all.sh` on macOS will not catch a missing include.
4. **Audio never drops.** Worst-case render budget ≤ 70% of the sample period
   (44.1 kHz: 8,730 cycles = 15.9 µs/sample at 550 MHz). The redesign budgets in cost units
   (1 u = one plain lean voice): the governor's 85% line is 33 u at 550 MHz, ~31 u at 520
   (`DBOY_CPU_520`, the default since K0); an average voice must cost about 1.4 u or less (derived, estimate until K1/K3), excluding COLOUR
   (~0.36 u per busy lane) and effects (5 u target): three separate budget lines (`embedded-perf`). No heap allocation in audio/render
   paths. Board-level rules (DMA reach, cache, NVIC, blocking I/O) are the Hard Hardware
   Contract in `docs/HARDWARE_AUDIT.md`.
5. **Memory is tight in RAM, not flash.** On the release image RAM_D1 (AXI) is ~96% used;
   flash ~58%, DTCM ~74%, ITCM ~75% of its 60 KB `tools/gen_itcm.py` budget (the list is stale; see `embedded-perf`). Exact
   numbers: `--print-memory-usage` (printed by CI's ARM job). State the delta in the PR when
   a change moves any region.
6. **No direct pushes to `main`.** Branch → PR → review + test → squash merge, and merge only
   with `tools/merge_pr.py N`: it merges on the PR's own green with no rebase (it refuses a red
   check, a conflict, or a red `main` until a main run is green again). `main` runs the full set once per batch and a red `main`
   reverts the PR that broke it (`tools/main_red.py`). Merge `main` into your branch only when it
   conflicts or a contract you depend on changed: every push reruns your CI (minutes are paid for).
   Branch protection can't be enforced on this plan; it's a rule we keep.
   **Subscribe to PR activity only on a PR you opened.** A PR's events go to one session, so
   subscribing to someone else's takes its CI and review events away from the author (this stalled
   266, 425 and 431). To watch another stream's PR, read it with `gh api` when a wake or your own
   scheduled check-in comes, or ask its thread.

## The redesign (in flight from 2026-12-19)

The instrument is being redesigned: parts become lane-owned sounds, rhythm comes from steps
or small **worlds**, sound from a registry of **engines**. Work runs as an issue tree (epics
#110 to #117); each issue names its files, skill, reviewer and done check. Rules every stream
follows, on top of the non-negotiables:

- **No fixed counts.** Every capacity is one constant in `core/Capacity.h`. A literal count
  in a contract, loop bound, array size or file section fails CI (`// count-ok: <reason>`
  waives one line and is listed in the slice report). A named `constexpr` inside a unit's
  own file (a DSP table size) is fine.
- **Registries, not switches.** Worlds, engines, views, cards, FX and parameters are rows in
  a `constexpr` registry keyed by append-only ids (`core/Id.h`, `core/ParamId.h`
  `{UnitId, index}`, never ranges). Files store ids, never table positions. Adding a unit is
  a row and a file: see the `add-a-kernel` skill.
- **Slots with defaults** wherever a resource is shared (amp, insert FX, listens, world
  slots, the card table).
- **Phase A is behaviour-preserving.** Issues labelled `behaviour-preserving` leave every
  screen golden, LCD pixel stream and audio render unchanged (within stored tolerance). The
  one planned break was the cutover (X09, landed 2026-12-20).
- **The change manifest.** A PR that changes any golden or loosens a ledger budget adds one
  row as a new file `docs/manifest/<date>-<topic>.md` (what, why, who asked; format in its
  README; `docs/CHANGE_MANIFEST.md` is the frozen history); CI fails without it. Budgets per
  owner per region are in `docs/LEDGER.md`; a floor not yet met is a ratchet. A PR that moves
  any LEDGER Kernels row by more than 1% re-seeds that row from CI's figure, either way; a
  manifest entry only when the row goes up. The drift never lands on the next PR.
- **Every PR states its slice-report delta** (memory per region, instructions per audio block,
  goldens, demo score) once the slice report lands (#121).
- **The finish line is the demo project** and its scripted play-through, a CI test: a change
  that makes a feel test worse is wrong, whatever it saves.
- **Contracts are headers** (the header is the contract): C1 tick + note event `core/Tick.h`,
  `core/NoteEvent.h`; C2 world `worlds/World.h`; C3 engine `engines/Engine.h`, `core/ParamDef.h`;
  C4 view `views/View.h` (draft, frozen by the second view); C5 effect models `fx/FxModels.h` (all under `firmware/src/`). A contract
  change goes through the architecture reviewer named in the issue.

## Sequencing changes: no rebases, few conflicts

Parallel streams collide on a few hot files. The integrator (thread "Sequence the instrument
redesign roadmap") holds the map and hands out turns; the issue names the hot files it touches.

- **Hot files:** `app/Sequencer.*`, `app/Transport.h`, `app/Ui.*`, `app/modes/Views.*`,
  `docs/LEDGER.md`, `tests/app/golden/` (pgm + `hashes.txt`), `tests/play/scripts` + `golden`,
  `web/www/web-state.js`.
- **One open PR per hot file.** A stream that needs a held file stacks behind the holder: it
  starts on its other files, or waits for the land, and never edits the held file in parallel.
  The integrator decides the order when the stream launches.
- **More than one PR per thread is fine.** A thread may open extra branches named
  `claude/<thread>-<topic>` (Jordan, 2026-12-21) so independent PRs don't wait on each other. The
  hot-file rule still applies per file, not per thread: two PRs from one thread that share a hot
  file queue like any other two.
- **The head of a hot-file queue has right of way.** While it is in its final CI, every other
  PR touching its files (LEDGER included) holds its merge until the head lands. The integrator
  labels the head `right-of-way`, and `tools/merge_pr.py` refuses the others.
- **Never rebase; merge main in.** A manifest line is a new file in `docs/manifest/` (one per PR),
  so two PRs' lines never conflict.
- **Generated files are regenerated after the merge, never hand-merged:** screen goldens
  (`DBOY_UPDATE_GOLDEN=1`, see `verify-and-ship`), hit goldens, `web-state.js`
  (`tools/gen_web_state`).
- **A ledger row in conflict** takes main's value plus your own delta, and your manifest line
  names both.
- **A one-off ledger raise** (a growth waiver, a looser floor) needs a note to the integrator
  before the PR goes up; the integrator restores the budget after it lands.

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
- **Stage what only the board can prove.** A board-only change lands behind a CMake option
  that defaults OFF; it is A/B-tested on the board, and a one-line PR flips the default once
  its row in `docs/BOARD_TESTING.md` passes.
- **Every control says what it is.** A knob on a built face shows the name players use; a knob that does nothing, or is
  greyed without saying why when turned, can only be one already listed in `tests/app/golden/controls_blank.txt`, which
  only shrinks (`ctest -R controls`, which also generates `docs/CONTROLS.md`). Device text, docs and board sheets name a
  knob by its on-screen label, never by a number (`ctest -R knob_names`). Every key behaviour has a `KeyMap.h` row.
  A label cut with an ellipsis says nothing: `tests/app/text_cuts.txt` holds each screen state's cut texts and only shrinks
  (`screens_golden`).
- **Audio for ears comes from the board's voice.** Any render shared for listening or judgement
  (a Starter, a world, a preset, the demo) is built the way the board is (`DBOY_LEAN`: the lean
  voice, `render_song_lean`, `demo_listen`, `lean_bench`). The plain `render_song` plays the
  CATHODE fork, where engines fall back to its default sine; it is a regression and null-test tool,
  and it says so on every run. Label every shared WAV with the binary and commit that made it.
- **Token and minute discipline** (paid on every turn and every push). One canonical home per
  fact: point, don't restate. Read by range (`grep -n`, then `sed -n a,bp`), never a whole big or
  generated file (LEDGER, HARDWARE_AUDIT, CHANGE_MANIFEST, Fonts.cpp, goldens). **One push per
  review round:** a reviewer sends every finding in one message; the author fixes all, runs
  `check_all --quick`, pushes once (each push is a full PR run, ~15 runner-min plus a wake).
  **Ask GitHub, not peers:** checks, labels and PR state answer "green / merged / my turn"
  without a message.

## Skills (`.claude/skills/*`)

- **verify-and-ship** — the build/test/PR feedback loop end to end.
- **solid-refactor** — the repo's signature decomposition method, test-pinned.
- **embedded-perf** — memory topology, render/audio budgets, the cost model (routes to
  `docs/HARDWARE_AUDIT.md` for silicon facts).
- **viewport-redesign** — the play-first UI research turned into a working method.
- **add-a-kernel** — adding a world or an engine as a registry row and one file, with its tests.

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
| Every key and knob a player can reach (generated) | `docs/KEYMAP.md`, `docs/CONTROLS.md`, `docs/SCREENS.md` |
| Redesign contracts, ledger, change manifest | the contract headers (above), `docs/LEDGER.md`, `docs/manifest/` (history: `docs/CHANGE_MANIFEST.md`) |
| UI concept & plan (pre-redesign: **superseded for modes, keys and layout** by the redesign issues) | `docs/UI_CONCEPT.md`; history in `docs/archive/` (`FIRMWARE_UI_PLAN.md`, `UX_REVIEW*.md`) |
| Outside influences (logue SDK, Mutable Instruments, Anyma Phi, Phazerville, Hydrasynth…) and what each teaches | `docs/INSPIRATION.md` |
| MIDI DIN control (PC, CCs) for players | `docs/MIDI.md` |
| Storage / presets / slices / FX | `docs/STORAGE.md`, `docs/PRESETS_AND_WAVETABLES.md`, `docs/SLICES.md`, `docs/FX_ANALYSIS.md` |
