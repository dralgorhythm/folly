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
6. **Before a push: `tools/format.py` (lays out the C++), `tools/check_all.sh --quick`**, and `tools/arm_check.py --seed` for firmware code (CI's compiler and counts on your machine).
   Work isn't done until they pass; a push to learn a number costs a full CI run.
7. **Nothing goes to `main` but a squash merge by `tools/merge_pr.py N`.** Merge main in, never rebase, and only on a conflict or a contract
   change. Subscribe only to PRs you opened: a PR's events go to one session.

## Merging: the go is given

A maintainer's agent opens pull requests ready for review and merges its own when the checks are green and any named review is done: the owner's standing go,
which wins over a skill that says to wait. Don't step on work in progress (`docs/WORKFLOW.md`). Still ask for a release, for anything sent outside the
project, and for what can't be undone. Working for somebody else? Open the pull request and leave the merge to a maintainer.

## How we build

- **A new kind of thing is a registry row and a file**, never a `switch` or a count: ids are append-only (`core/Id.h`, `core/ParamId.h`), files
  store ids and not positions, capacities live in `core/Capacity.h` (or `core/capacity/`, when few files use one). A shared resource is slots with defaults.
- **Contracts are headers** under `firmware/src/`: C1 `core/Tick.h`, `core/NoteEvent.h`; C2 `worlds/World.h`; C3 `engines/Engine.h`,
  `core/ParamDef.h`; C4 `views/View.h` (the host's own: a World draws through C2's `face`); C5 `fx/FxModels.h`, `fx/lane/LaneFx.h`.
  A change to one, or to this file or a skill, says so in its pull request, and waits for
  the architecture reviewer a maintainer names.
- **The screen is the instrument.** The first face of a page draws its state as shapes that move with the sound, not a text list or a blank
  field. A control shows the name players use, and says why when it does nothing. Docs name a knob by its label, never by a number.
- **A feature ships with the presets, kit or Starter that shows it** (`docs/PRESET_STRATEGY.md`).
- **Only the board can prove some things.** Those land behind a CMake option, default OFF, with a file in `docs/board_checks/`.
- **One concern per PR**: moving code, changing behaviour and formatting are apart. A changed golden or a looser budget has its reason in the pull request.
- **Comments are for what the code can't say**: a unit, a hazard, who owns it (the interrupt or the main loop), a rule a caller must keep, a
  choice that looks wrong and is meant. One line; a contract header says both sides' rules, and shortening one never changes whom a rule binds.
  Markers a tool reads stay. No history, dates, issue or card numbers, refused ideas or "today": those go in the pull request. If the code
  needs a paragraph, change the code.
- **Spend tokens and minutes on purpose.** Read big and generated files by range (LEDGER, KEYMAP, `Fonts.cpp`, goldens).
  A reviewer sends every finding at once, the author fixes all and pushes once. Ask GitHub whether something is green.

## Where things are

| For | Read |
|---|---|
| The way round the code: the two loops, the folders | `docs/ARCHITECTURE.md` |
| To change one thing: what to edit, which test proves it, setting up a machine. A World, an engine or an effect | `docs/CHANGING.md`; the `add-a-kernel` skill |
| What to work on, how changes go in. Building, testing, a red check | GitHub Issues, the one labelled `queue`, `docs/WORKFLOW.md`; the `verify-and-ship` skill |
| What limits the board, and how to measure it. Hardware facts and rules | `docs/PERFORMANCE.md`; `docs/HARDWARE_AUDIT.md` |
| The board: proving something, bringing it up. An audit. A release, its licences | `docs/BOARD_TESTING.md`, `docs/BRINGUP.md`; `docs/AUDIT.md`; `docs/RELEASE.md`, `docs/RELEASE_LICENSING.md` |
| How a scene is lit and moves; how a person is drawn | `docs/PLACES.md`; `docs/PEOPLE.md` |
| Every key, knob and page (generated). Card files, presets, wavetables | `docs/KEYMAP.md`, `docs/CONTROLS.md`, `docs/SCREENS.md`; `docs/STORAGE.md`, `docs/PRESETS_AND_WAVETABLES.md` |
| Why a feature behaves as it does | `docs/STEP.md`, `docs/SAMPLE_BROWSER.md`, `docs/RECORDING.md`, `docs/SLICES.md`, `docs/LOOPS.md`, `docs/EXPORT.md`, `docs/MIDI.md` |
| How a song, kit or phrase should play; what other instruments taught us | `docs/SONGWRITING.md`; `docs/INSPIRATION.md` |
| The player's manual and credits | `web/tools/make_manual_page.py` (its header) |
