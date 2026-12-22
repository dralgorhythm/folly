# AGENTS.md — working in Nemesis

The map for any agent working here. Routing, not content: it points to the one
canonical place for each fact and stays short. Read this first; load a skill or a
`docs/` file when the task needs it.

## What this is

Nemesis is **free firmware for the Randomwaves Drumboy Pro**, plus a web version
that runs the **same C++** in a browser (WASM). The product is **Folly**: a drum machine that
plays small worlds, ten lane-owned sounds from a registry of engines (redesign, below).
Independent project; not made or supported by Randomwaves.

- **Firmware target:** STM32H723ZGT6 (Cortex-M7 @ 520 MHz default, FPv5 double FPU, 128 KB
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

1. **`tools/check_all.sh` passes.** `--quick` = host tests + preset data (1 min, 4 after a big compile); the full run
   adds WASM/headless Chrome and the ARM build, and fails on a skipped step (`--allow-skip` accepts
   a partial run). CI runs the tiers in `verify-and-ship`.
2. **Golden screen gate stays green.** Any `Ui` change is pinned by
   `tests/app/golden/*.pgm`. A change that *means* to change pixels says so and
   regenerates them (`DBOY_UPDATE_GOLDEN=1`); otherwise references never move.
3. **Builds on Linux, not just macOS.** Include your own `<cmath>`/`<math.h>` etc.;
   `check_all.sh` on macOS will not catch a missing include.
4. **Audio never drops.** Budgets are in cost units (1 u = one plain lean voice; the governor's
   85% line is ~31 u at 520 MHz) and live in `embedded-perf` with the rules for code the audio ISR
   runs: `-O2` (never the `-Os` cold glob), no heap, nothing built on first use, no library call on a
   note-on or step (libm transcendental, 64-bit divide or modulo; build it ahead in the main loop),
   smoothing at control rate, per-block work only when a generation moved, and a QEMU Kernels row
   for everything it runs (the sampler, sequencer and mixer included). Board-level
   rules are the Hard Hardware Contract in `docs/HARDWARE_AUDIT.md`.
5. **Every stored byte has an owner and a budget** (`docs/LEDGER.md`, from the ARM `.map`;
   CI's ARM job prints `--print-memory-usage`, so quote it, don't copy it here). A buffer is sized
   from its measured peak and a test holds that peak (never a round guess); a ring's precision is
   chosen per ring against a measured noise floor. State the delta in the PR when a region moves.
6. **No direct pushes to `main`.** Branch → PR → squash merge, only with `tools/merge_pr.py N`
   (merges on the PR's own green, no rebase; refuses a red check, a conflict, a red `main`, or a tree that breaks a quick check or a memory floor with what `main` has now).
   `main` runs the full set per batch and `tools/main_red.py` reverts the PR that broke it. Merge
   `main` in only on a conflict or a contract change: every push reruns your CI.
   **Subscribe to PR activity only on a PR you opened** (events go to one session; taking another's
   stalled 266, 425 and 431); read others' PRs with `gh api`.

## The redesign (in flight from 2026-12-19)

The instrument is being redesigned: parts become lane-owned sounds, rhythm comes from steps
or small **worlds**, sound from a registry of **engines**. Work runs as an issue tree (epics
#110 to #117); each issue names its files, skill, reviewer and done check. Rules every stream
follows, on top of the non-negotiables:

- **No fixed counts.** Every capacity is one constant in `core/Capacity.h`, or in `core/capacity/` when few files size themselves by it. A literal count
  in a contract, loop bound, array size or file section fails CI (`// count-ok: <reason>`
  waives one line and is listed in the slice report). A named `constexpr` inside a unit's
  own file (a DSP table size) is fine.
- **Registries, not switches.** Worlds, engines, views, cards, FX and parameters are rows in
  a `constexpr` registry keyed by append-only ids (`core/Id.h`, `core/ParamId.h`
  `{UnitId, index}`, never ranges). Files store ids, never table positions. Adding a unit is
  a row and a file: see the `add-a-kernel` skill.
- **Slots with defaults** wherever a resource is shared (amp, insert FX, listens, world
  slots, the card table).
- **`behaviour-preserving` issues** leave every screen golden, LCD pixel stream and audio render
  unchanged (within stored tolerance).
- **The change manifest.** A PR that changes any golden or loosens a ledger budget adds one
  row as a new file `docs/manifest/<date>-<topic>.md` (what, why, who asked; format in its
  README; `docs/CHANGE_MANIFEST.md` is the frozen history); CI fails without it. Budgets per
  owner per region are in `docs/LEDGER.md`; a floor not yet met is a ratchet. A PR that moves
  any LEDGER Kernels row by more than 1% re-seeds it, either way; a manifest entry only when the
  row goes up. **Run `tools/arm_check.py --seed` before pushing firmware code:** CI's compiler and
  counts on your machine, so nobody pushes to learn a number
  (Linux x86-64; elsewhere read CI's ARM job).
- **Every PR states its slice-report delta** (memory per region, instructions per audio block,
  goldens, demo score).
- **The finish line is the demo project** and its scripted play-through, a CI test: a change
  that makes a feel test worse is wrong, whatever it saves.
- **Contracts are headers** (the header is the contract): C1 tick + note event `core/Tick.h`,
  `core/NoteEvent.h`; C2 world `worlds/World.h`; C3 engine `engines/Engine.h`, `core/ParamDef.h`;
  C4 view `views/View.h` (draft, frozen by the second view); C5 effect models `fx/FxModels.h` (all under `firmware/src/`). A contract
  change goes through the architecture reviewer named in the issue.

## Sequencing changes: no rebases, few conflicts

The integrator (thread "Sequence the instrument redesign roadmap") holds the order; the issue
names the hot files it touches.

- **Hot files:** `app/Sequencer.*`, `app/Transport.h`, `app/Ui.*`, `app/modes/Views.*`,
  each picture in `tests/app/golden/` (a file, not the folder), `tests/play/scripts` + `golden`, `web/www/web-state.js`.
  Several PRs may be open on one hot file: most don't touch the same lines. The queue's head carries the
  `right-of-way` label, and `tools/merge_pr.py` holds another PR only when a trial merge says it would put
  the head in conflict. Say in the PR which hot files it edits.
- **`docs/LEDGER.md` is not hot** (Jordan 2026-12-21). Re-seed your rows in the PR itself
  and merge on your own green. If main moved a row you re-seed, merge main in and take
  main's value plus your own delta.
- **Several PRs per thread are fine** on `claude/<thread>-<topic>` branches.
- **Never rebase; merge main in.** Generated files are regenerated after the merge, never
  hand-merged (screen and hit goldens with `DBOY_UPDATE_GOLDEN=1`, `web-state.js` via
  `tools/gen_web_state`, the manual's facts with `DBOY_UPDATE_GOLDEN=1 tests/build/manual_facts_test`;
  its pages are not in git). A ledger row in conflict takes main's value plus your own delta.
- **A one-off ledger raise** needs a note to the integrator before the PR goes up; the
  integrator restores the budget after it lands.

## How we work (the house style)

- **SOLID, the repo's way** (`solid-refactor`): extract cohesive
  collaborators, descriptor tables over parallel `switch`es, role interfaces, the board behind
  abstractions. A new kind of thing is a registry row and one file; a second copy of a pattern
  (a smoother, a ring, an "ahead" builder) becomes one shared type before a third appears.
- **Systems & feedback loops.** Treat the panel, the engine and the two build targets
  as one system with explicit contracts (`ModeController`, `Services` roles,
  `UiFrameState`). Prefer a tight loop that *proves* each step over a big leap:
  characterization test → one small change → green → repeat (strangler pattern).
- **Measure, don't guess.** A performance change carries a number (QEMU row, board DWT); "a
  change with no number does not merge". A cache or ITCM claim is proven on the full mix, not on
  one kernel that fits the 32 KB I-cache. See `embedded-perf`.
- **One concern per PR.** Mechanical extraction, behaviour change, and formatting are
  separate commits/PRs so review and the golden gate stay meaningful.
- **Stage what only the board can prove.** A board-only change lands behind a CMake option
  that defaults OFF; it is A/B-tested on the board, and a one-line PR flips the default once
  its row in `docs/BOARD_TESTING.md` passes.
- **The play face is the instrument** (`viewport-redesign`): face one of every page draws its
  state as shapes that move with the sound, never a blank field or a text list (lists live only on
  FX SLOTS, SOUNDS, PROJECTS, INFO); an empty state names the key that fixes it; worlds and global pages
  share one colour language.
- **Every feature ships with sounds that show it.** A new engine, knob, effect, world, card or way of playing brings its presets, kits or Starter with it
  (`docs/PRESET_STRATEGY.md`; `tools/feature_sets.py` fails on one with no example; `content/data/owed_sets.txt` only shrinks).
- **Every control says what it is.** A knob on a built face shows the name players use; a knob that does nothing, or is
  greyed without saying why when turned, can only be one already listed in `tests/app/golden/controls_blank.txt`, which
  only shrinks (`ctest -R controls`, which also generates `docs/CONTROLS.md`). Device text, docs and board sheets name a
  knob by its on-screen label, never by a number (`ctest -R knob_names`). Every key behaviour has a `KeyMap.h` row.
  A label cut with an ellipsis says nothing: `tests/app/text_cuts.txt` holds each screen state's cut texts and only shrinks
  (`screens_golden`).
- **Every text has room round it, at every value.** `tests/app/test_text_fit.cpp` walks every page with long names and extreme values;
  a finding is fixed on the page (`fitText`, `wrapLines` in `gfx/pages/Page.h`), not allowed in the test.
- **Audio for ears comes from the board's build.** Since CATHODE went (N-C5 #368) the host
  renders (`render_song`, `demo_listen`) play the board's engine lanes; label every shared WAV
  with the binary and commit that made it.
- **Token and minute discipline** (paid on every turn and every push). One canonical home per
  fact: point, don't restate. Read by range (`grep -n`, then `sed -n a,bp`), never a whole big or
  generated file (LEDGER, HARDWARE_AUDIT, CHANGE_MANIFEST, Fonts.cpp, goldens). **One push per
  review round:** a reviewer sends every finding in one message; the author fixes all, runs
  `check_all --quick`, pushes once (each push is a full PR run, ~15 runner-min plus a wake).
  **Ask GitHub, not peers:** checks, labels and PR state answer "green / merged / my turn"
  without a message.

## Skills (`.claude/skills/*`)

`verify-and-ship`, `solid-refactor`, `embedded-perf`, `viewport-redesign`, `add-a-kernel`. Each file's front matter says when to load it.

## Doc index (canonical homes)

| For… | Read |
|---|---|
| How changes go in | `docs/WORKFLOW.md` |
| How we audit: what counts as a finding, scores, Prevention | `docs/AUDIT.md` |
| Hardware ground truth, agent contract, profiling playbook | `docs/HARDWARE_AUDIT.md` |
| What each kernel costs, what each memory region holds | `docs/LEDGER.md` |
| What CI/WASM must prove vs the board; how to test on the board (SD-only, probe) | `docs/BOARD_TESTING.md` |
| Install by SD, drive the board from a script, what to change when a layer fails | `docs/BRINGUP.md` |
| Making a release: the card package, the site, what to check | `docs/RELEASE.md` (what the licences oblige: `docs/RELEASE_LICENSING.md`) |
| Every key and knob a player can reach (generated) | `docs/KEYMAP.md`, `docs/CONTROLS.md`, `docs/SCREENS.md` |
| Redesign contracts, change manifest | the contract headers (above), `docs/manifest/` (history: `docs/CHANGE_MANIFEST.md`) |
| Outside influences (logue SDK, Mutable Instruments, Anyma Phi, Phazerville, Hydrasynth…) and what each teaches | `docs/INSPIRATION.md` |
| The player's manual and credits page: prose in `web/manual/`, tables from the code | `web/tools/make_manual_page.py` (its header says how) |
| MIDI DIN control (PC, CCs) for players | `docs/MIDI.md` |
| What set of presets, kits or Starters a feature ships with, and what the library covers | `docs/PRESET_STRATEGY.md` |
| The card / presets and banks | `docs/STORAGE.md`, `docs/PRESETS_AND_WAVETABLES.md` |
| Why the tracker, sample knobs, recorder, slices, loops and export behave as they do | `docs/TRACKER.md`, `docs/SAMPLE_BROWSER.md`, `docs/RECORDING.md`, `docs/SLICES.md`, `docs/LOOPS.md`, `docs/EXPORT.md` |
| The retired engine (CATHODE) and the plans and reviews from before the redesign | `tests/ref/`; the documents are in git at `33d15ff8` |
