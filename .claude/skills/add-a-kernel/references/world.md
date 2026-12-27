# A World

**Files:** `core/Id.h` (its id) · `worlds/<World>.h`, `.cpp` (the rules, its knobs and presets, `kDesc`) · `worlds/<World>Face.cpp` (the drawing) · `worlds/Registry.cpp` (its row) ·
`tests/worlds/<World>Bounds.h`, `test_<world>.cpp` · `tests/qemu/kernels.cpp` (its row `world.<name>`) and LEDGER · a painter in `tools/art` and its picture in `tests/board/backdrops` ·
`tests/app/ScreenStates.h`, `test_screen_budget.cpp` · `content/deck/cards.json` (its Starter).
A short one to copy: `worlds/Fireflies.cpp`.

## Rules

- **Whole numbers only:** the kernel's includes end with `#pragma GCC poison float double`. Sines and curves come from literal tables.
- **Dice are counted** (`core/Random.h`), never one shared stream. The `mischief` knob is the only noise, and the World sets `mischiefFired` when it mattered.
- **State** is at most `cap::kWorldBytes`, trivially copyable, with no pointers: CYCLE and TEMP copy it whole.
- **The host's jobs, not yours:** CYCLE, Energy and DENSITY (they cut by `rank`; 0 is the most essential), QUANTIZE, merging and taps. A World never sees samples, seconds, BPM or another World.
- `face` reads a published copy and clamps every index. It is a still frame with about 16 small moving marks, redrawn only where they moved.
- A knob that jumps between named settings but lies on one line for the eye sets its bit in `glides`: the face then sees the value on its way.
- Where the setup alone can silence a channel, fill `why`: the page's title says it. The test walks every setting both ways: words mean silence, and silence has words
  (`testWhySilent`, `tests/worlds/test_owls.cpp`). Each kind of words needs a screen state.

## Tests

- **Bounds:** for each preset, hits a bar, share on the 16th grid, repetition across bars, longest silence. Each named reading moves 15% of full scale within 8 bars in some preset, or
  movers have nothing to follow.
- **Goldens:** the hits `(tick, channel, vel, value, rank)` of each preset, 3 seeds, 16 bars, exact.
- **Properties:** Mischief 0 with CYCLE loops exactly; rank and value depend on the inputs alone, which Energy relies on.
