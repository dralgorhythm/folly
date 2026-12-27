---
name: add-a-kernel
description: Checklist for a world, an engine or a lane effect: contract, tests, bounds, cost. Use when writing or changing anything under firmware/src/worlds/, engines/ or fx/lane/.
---

# add-a-kernel

## Overview

Worlds propose hits, engines make sound, a lane's effects change it. All are **pure code** that
never touch `Project`, `Ui` or `Instrument`, built and proven on the host. Adding one is
**a registry row and a file**. The contracts are the headers (`worlds/World.h` C2,
`engines/Engine.h` C3, `fx/lane/LaneFx.h` C5, `core/*`); where one disagrees with this skill, the
header wins and this skill gets fixed.

## Shape (every kind)

- **One `.cpp` per unit** (plus `<World>Face.cpp` for a world's drawing). Code added to a
  shared file changed GCC's inlining and slowed the old path 2-14% on M7 code.
- **A descriptor row** in the kind's `Registry.cpp` (effects: `kEffects` in `fx/lane/LaneFx.cpp`), keyed by a new **append-only `UnitId`**
  (`core/Id.h`). Never reuse, renumber or remove an id; CI's id check fails if you do. Until main gives the unit its number,
  it takes one from 20000..20999 (`docs/CHANGING.md`, "Numbers").
  Parameters are `ParamId {unit, index}`; indices only grow.
- **No counts.** Sizes come from `core/Capacity.h` (`cap::kWorldBytes`, `cap::kVoiceBytes`,
  `cap::kListenPoints`, …). A named `constexpr` for a table inside your own file is fine; a
  literal count in a loop bound or array size fails the lint.
- **Declared budgets with `static_assert`s**: `stateBytes` / `patchBytes` / `voiceBytes` /
  `arenaBytes` under their caps. SDRAM is taken in `init` only.
- **Both targets.** Add sources to the folder's sources list (picked up by firmware, host
  tests and web). Never `#ifdef` behaviour between board and browser.

## Worlds (C2)

- **Integer only, enforced:** the kernel file ends its includes with
  `#pragma GCC poison float double`. Sines and curves come from committed literal tables.
- **Randomness is counter-based** (`core/Random.h`, never one shared stream); the
  `mischief` knob is the only noise term, and the world sets `mischiefFired` when it mattered.
- **State ≤ `cap::kWorldBytes`, trivially copyable, no pointers** (CYCLE and TEMP shadows `memcpy` it).
- The host does CYCLE, Energy/DENSITY thresholds on `rank`, quantize, merging and taps: don't
  repeat them in the world. A world never sees samples, seconds, BPM or another world.
- `face`, required, reads a published copy, clamps every index, and stays within design L19 (`docs/DESIGN.md`): a static
  frame plus at most ~16 small moving marks.
- A knob that jumps between named settings but lies on one line for the eye sets its bit in `glides`: the face then sees the value on its way.
- Where the setup alone can silence a channel, fill `why`: the page's title says it. Its test walks every setting, both ways: words mean silence, and
  silence has words (`testWhySilent`, `tests/worlds/test_owls.cpp`). Give each kind of words a state in `tests/app/ScreenStates.h`, so `text_fit` sees it.

## Engines (C3)

- `compile` is rare (a value changed, or a note with locks): continuous gestures arrive through
  `ModIn`, never by recompiling per block.
- `render` takes the lane's voices together; inside the loops, copy voice state to locals.
- Name your listen points and which modes each allows; leave out `Smooth` where moving it is dear.
- The knob named `TUNE` is the host's word for the whole sound's pitch (`engines/Engine.h`, at `params`): give it `Display::Pitch` with 600 as written if
  the sound is to follow a key, and call no other knob that.
- Honour `shed` masks so the governor's cuts stay cut.
- Fill `level`: pass each segment's output peak to a `dsp::Level` in the loop that writes it (W13 B; the steal order and the
  governor's tail rung read it). Set `kDecaysHeld` if the sound falls away under a held key. `tests/engines/test_level.cpp` checks it.
- `render` gets segments of 1 to 32 samples, because the host splits the block at event
  offsets: never assume a fixed `n`, and keep no per-call state that depends on it.
- Names are load-bearing: an engine's render is `engines::<name>::(anonymous)::render` and its row
  `engines::<name>::kDesc` (in `engines/Registry.cpp`). `tools/itcm_cover.py` finds the hot code behind the
  row's indirect call by those names, and fails a linked row whose render it can't find.
- `presetRows(kPresets)` comes last in the row, before the optional members (a knob that waits, a chord in one voice). They are the engine's own presets: the kits, the tests and the ITCM scenes find them there. `tests/app/test_units.cpp` names what a new
  engine or World still lacks.
- An engine gets a `sweep` line in `tests/qemu/costs.cpp`: CI holds its `cost()` and what each shed rung claims to the M7's instruction counts.
- Re-strike declicks (1-2 ms); no NaN or denormals.
- `compile` gets its values as they are stored, and nothing on the way bounds them (the check there cost every note start 1.5%): the song's reader and the
  knobs keep them in range, a write the audio interrupt got into does not. A value that indexes a table, bounds a loop or tunes a filter is clamped where it is
  read: `asKnob(v, i)` as METAL has it, over `dsp::held` (`engines/EngineDsp.h`). `tests/audio/test_engine_lanes.cpp` gives every engine in the registry any int16 in every value
  from its start values and from each preset, puts the sound back and plays the next note, and fails on a sound that never comes back, a sample that is no
  number or one of 1,000 and more: a new engine is tried without being named there. Behind it the lane ends the voices of a block that ends so
  (`EngineLanes::endGone`), so the next note sounds; the test fails if that ever had to happen.

## Effects a lane holds (`fx/lane/`)

- Write only the effect, 100% wet, and about as loud as what came in. WET, the order, fades, clearing its line, sleep and movers are the host's.
- State is at most `cap::kFxStateBytes`, starts as zeros and lives in DTCM. The one line (`cap::kFxLineBytes`) is SDRAM: count the places a block touches.
- `set()` runs every block while a mover turns a value: no libm, and what is heard glides from there. `process` gets 32 or 64 samples.
- The host holds every value to its knob's range before `set()` sees it, a mover's reach included (`fx/lane/LaneFx.cpp`); `tests/fx/lane_fx.cpp` tries every effect in the registry with any int16.
- Its QEMU rows, `fx.lane.<name>[.<model>]`, come from the registry: write the counts the check names into the ledger. `cost()` is refused when the board's model disagrees (`tests/qemu/lane_costs.cpp`: every model, value and preset); `lite` is a cheaper way to sound nearly the same, for the governor.
- It also carries: its value ids (`tests/core/ids/lane_fx.ids`), its case in `tests/fx/lane_fx.cpp`, a line in `kSlotLoads` (`board/SessionParts.cpp`),
  its scene (`gfx/scenes/`, a number in `core/PictureId.h`, its row in `kPlaces`, `gfx/pages/SlotPage.cpp`) and a card kit that holds it.

## Done (tests a kernel PR carries)

1. **Bounds first**, in the test and nowhere else, committed before the kernel. A world's `tests/worlds/<World>Bounds.h`: groove
   per preset (hits a bar, share on the 16th grid, repetition across bars, longest silence), and each named reading moving 15% of
   full scale within 8 bars in some preset, or movers have nothing to follow. An engine's `kBounds` in `tests/engines/test_<engine>.cpp`:
   level, spectral centroid, pitch, decay; `Measure.h` checks what holds for all (decay within ±10% of the descriptor, the jump at a
   re-strike, velocity, idle). A golden outside its bounds fails, even as the kernel's first output.
2. **Goldens.** Worlds: hit lists `(tick, channel, vel, value, rank)` per preset × 3 seeds
   × 16 bars, exact (a world never knows lanes; those exist only after the host's taps). Engines: renders per preset, **toleranced, never hashed** (float moves with inlining).
3. **Properties.** Worlds: Mischief 0 with CYCLE loops exactly; rank and value are a pure
   function of the same inputs (the host's Energy threshold relies on it); same input hits give
   the same output. Kernels never emit probes; tests that need to see why something was
   silenced read the host's `core/Probe.h` trace. Engines: identical second run.
4. **Parity.** The same hit list (world) or render within tolerance (engine) from the WASM build. Your `tests/<folder>/test_*.cpp` runs there
   unchanged (`tests/kernels.cmake`; CI's web job and `check_all.sh` run it): `emcmake cmake -S tests -B build-kernels && cmake --build build-kernels && ctest --test-dir build-kernels`.
5. **Cost.** Instructions per tick or per block from the ARM build under QEMU, recorded in the
   ledger; the unit estimate against the engine's cost gate (board DWT later, never a merge gate).
6. **Its set.** The presets, kit and Starter that show it (`docs/PRESET_STRATEGY.md`); `tools/feature_sets.py check` names what is missing.
7. **Contract diff** if you are the second implementation of a kind: what the contract lacked
   and what you bent to fit it, in the PR, for the architecture reviewer.

## Feedback loop

1. Read the bounds and the contract header.
2. Write the property tests and bounds; then the kernel, one preset at a time.
3. Host tests green → WASM parity → QEMU instruction count → slice-report delta in the PR.
4. If a bound fails, the kernel is wrong, not the bound. A preset that sounds right and breaks one: the bound changes in a pull
   request of its own that says why, and the sound's owner or the audit reviews it: no check sees a bound that got looser.
