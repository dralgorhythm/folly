# An engine

**Files:** `core/Id.h` (its id; `playsSample()` if it plays samples) · `engines/<Engine>.h`, `.cpp` (the sound, `kParamDefs`, its pages, presets and `kDesc`) · `engines/Registry.cpp` (its row) ·
`app/Params.cpp` (`kEnginePresets`, for BROWSE) · `gfx/scenes/Scenes.cpp` (its places behind EXCITE and BODY) · `tests/core/ids/<engine>.ids`, `points.ids` · `tests/engines/test_<engine>.cpp` ·
`tests/qemu/costs.cpp` (a `sweep` line), `kernels.cpp` (rows `engine.<name>`) and LEDGER · `tests/app/ScreenStates.h`, `test_screen_budget.cpp` · `content/engines/presets.json` ·
the lists kept by hand: `ENGINES`, `SAMPLE_ENGINES` in `tools/prs.py`, the engines with presets in `tests/app/test_presets.cpp`, `kRows` in `tests/engines/test_bend.cpp` if its pitch is followed.
A short one to copy: `engines/Drum.cpp`.

## Rules

- `compile` is rare: a value changed, or a note has locks. Gestures arrive through `ModIn`, never by compiling again each block.
- **`compile` bounds what it reads.** Nothing on the way does, because a check there cost every note start 1.5%. A value that indexes a table, bounds a loop or tunes a filter is clamped where it
  is read: `asKnob(v, i)`, as in `engines/Metal.cpp`. `tests/audio/test_engine_lanes.cpp` tries every engine with any int16 in every value.
- `render` takes the lane's voices together; inside the loops, copy a voice's state to locals. It gets segments of 1 to 32 samples: assume no fixed `n`, and keep no state that depends on it.
- Name your listen points and the modes each allows. Leave out `Smooth` where moving it is dear.
- A knob named `TUNE` is the whole sound's pitch: `Display::Pitch`, with 600 as written if the sound follows a key. Call no other knob that.
- Honour the `shed` masks, so that what the load control takes stays away.
- Pass each segment's peak to a `dsp::Level` in the loop that writes it: the voice thief and the load control read `level`. Set `kDecaysHeld` if the sound falls away under a held key.
- Built at `-Os` unless `firmware/CMakeLists.txt` lists it: `-O2` for one whose loops of small calls get dearer, or only the inline flag, as BOW's. Count it both ways.
- `presetRows(kPresets)` comes last in the row, before the optional members.
- A note struck again doesn't click (1 to 2 ms). No NaN, no denormals.

## Tests

- **Bounds:** `kBounds` in its test: level, spectral centroid, pitch, decay. `Measure.h` checks what holds for all.
- **Goldens:** a render of each preset, with a tolerance and never a hash, because float moves with inlining. A second run is identical.
- **Cost:** CI holds `cost()`, and what each `shed` step claims, to the M7's instruction counts.
