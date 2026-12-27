# AGENTS.md: working in Nemesis

Free firmware for the Randomwaves Drumboy Pro (STM32H723), and the same C++ compiled to WASM for a browser. The product is **Folly**: a drum
machine that plays small worlds. This file holds what the code can't tell you. Load a skill or a `docs/` file when the work needs it.

## Never wrong about these

1. **Two targets, one codebase.** A behaviour holds on the board and in the browser, from the same source: never fork or reimplement it.
   Try ideas on the host or in the browser (seconds), then confirm on ARM.
2. **Data reaches the board by the SD card (carried by hand) and MIDI DIN, nothing else.** USB-C is power only. The web build is a demo and
   a test: it can't load into, sync with or edit the device, and web-only features don't count toward the finish line. Giving a job to the
   web or a companion app, or carrying an inherited page forward, is the owner's own decision: ask for it by itself.
3. **The finish line is the demo project** and its scripted play-through, a CI test. A change that makes a feel test worse is wrong, whatever it saves.
4. **Audio never drops.** Before writing code the audio interrupt runs (engines, worlds, effects, sequencer, sampler, mixer), read the audio-path
   rules in `embedded-perf`. A performance change with no number does not merge.
5. **Every stored byte has an owner and a budget** (`docs/LEDGER.md`). Size a buffer from its measured peak, with a test that holds the peak.
6. **Before a push: `tools/check_all.sh --quick`**, and `tools/arm_check.py --seed` for firmware code (CI's compiler and counts on your machine).
   Work isn't done until they pass; a push to learn a number costs a full CI run.
7. **Nothing goes to `main` but a squash merge by `tools/merge_pr.py N`.** Merge main in, never rebase, and only on a conflict or a contract
   change. Subscribe only to PRs you opened: a PR's events go to one session, and taking another's has stalled three.

## Merging: the go is given

A maintainer's agent opens pull requests ready for review and merges its own when the checks are green and any named review is done: the owner's standing go,
which wins over a skill that says to wait. Don't step on work in progress (`docs/WORKFLOW.md`). Still ask for a release, for anything sent outside the
project, and for what can't be undone. Working for somebody else? Open the pull request and leave the merge to a maintainer.

`brigade`, where it is installed, says how the owner wants plans, reviews, reports and changes to agent context. This repo wins on
branches, tests, staging, merges and audits.

## How we build

- **A new kind of thing is a registry row and a file**, never a `switch` or a count: ids are append-only (`core/Id.h`, `core/ParamId.h`), files
  store ids and not positions, capacities live in `core/Capacity.h` (or `core/capacity/`, when few files use one). A shared resource is slots with defaults.
- **Contracts are headers** under `firmware/src/`: C1 `core/Tick.h`, `core/NoteEvent.h`; C2 `worlds/World.h`; C3 `engines/Engine.h`,
  `core/ParamDef.h`; C4 `views/View.h` (the host's own: a World draws through C2's `face`); C5 `fx/FxModels.h`, `fx/lane/LaneFx.h`.
  The architecture reviewer (thread "Specify architecture contracts for launch") sees a change to one, or to this file or a skill.
- **The screen is the instrument.** The first face of a page draws its state as shapes that move with the sound, not a text list or a blank
  field. A control shows the name players use, and says why when it does nothing. Docs name a knob by its label, never by a number.
- **A feature ships with the presets, kit or Starter that shows it** (`docs/PRESET_STRATEGY.md`).
- **Only the board can prove some things.** Those land behind a CMake option, default OFF, with a file in `docs/board_checks/`.
- **One concern per PR**: moving code, changing behaviour and formatting are apart. A changed golden or a looser budget has its reason in the pull request.
- **Comments are for what the code can't say**: a unit, a hazard, who owns it (the interrupt or the main loop), a rule a caller must keep, a
  choice that looks wrong and is meant. One line; a contract header says both sides' rules, and shortening one never changes whom a rule binds.
  Markers a tool reads stay. No history, dates, issue or card numbers, refused ideas or "today": those go in the pull request. If the code
  needs a paragraph, change the code.
- **Spend tokens and minutes on purpose.** Read big and generated files by range (LEDGER, BOARD_TESTING, `Fonts.cpp`, goldens).
  A reviewer sends every finding at once, the author fixes all and pushes once. Ask GitHub, not another thread, whether something is green.

## Where things are

| For | Read |
|---|---|
| The way round the code: the two loops, the folders | `docs/ARCHITECTURE.md` |
| What to work on, the merge order, how changes go in | GitHub Issues by milestone, the one labelled `queue`, `docs/WORKFLOW.md` |
| Build, test, goldens, CI's tiers | the `verify-and-ship` skill |
| What the processor, memory and flash have left | `docs/PERFORMANCE.md` |
| Hardware facts and the rules for touching them | `docs/HARDWARE_AUDIT.md` |
| The board: proving something, bringing it up. A release, its licences | `docs/BOARD_TESTING.md`, `docs/BRINGUP.md`; `docs/RELEASE.md`, `docs/RELEASE_LICENSING.md` |
| How we audit, and what counts as a finding | `docs/AUDIT.md` |
| How a scene is lit and moves, which places are neighbours; how a person is drawn | `docs/PLACES.md`; `docs/PEOPLE.md` |
| Every key, knob and page (generated) | `docs/KEYMAP.md`, `docs/CONTROLS.md`, `docs/SCREENS.md` |
| Card files, presets, wavetables | `docs/STORAGE.md`, `docs/PRESETS_AND_WAVETABLES.md` |
| Why a feature behaves as it does | `docs/STEP.md`, `docs/SAMPLE_BROWSER.md`, `docs/RECORDING.md`, `docs/SLICES.md`, `docs/LOOPS.md`, `docs/EXPORT.md`, `docs/MIDI.md` |
| How a song, kit or phrase should play: before you write one | `docs/SONGWRITING.md` |
| The player's manual and credits | `web/tools/make_manual_page.py` (its header) |
| What other instruments taught us | `docs/INSPIRATION.md` |
| CATHODE, the retired engine; plans from before the redesign | git: `tests/ref/` at `3288f8421`; `docs/` at `33d15ff8` |
