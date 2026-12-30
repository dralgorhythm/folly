# A World

**Files:** `core/Id.h` (its id) · `worlds/<World>.h`, `.cpp` (the rules, its knobs and presets, `kDesc`) · `worlds/<World>Face.cpp` (the drawing) · `worlds/Registry.cpp` (its row) ·
`tests/worlds/<World>Bounds.h`, `test_<world>.cpp` · `tests/qemu/kernels.cpp` (its row `world.<name>`) and LEDGER · a painter in `tools/art` and its picture in `tests/board/backdrops` ·
`tests/app/ScreenStates.h`, `test_screen_budget.cpp` · `tests/worlds/golden` (its hits) · `docs/PLACES.md` (its row) ·
`content/deck/cards.json` (its Starter), and `content/kits/card.json` if that wants a new kit · `web/manual/words.txt` (its knobs' words; `facts.json` is generated).
One to copy: `worlds/Fireflies.cpp`; for `why`, `worlds/Owls.cpp`. Its stone in the start-up arch: an emblem in `ICONS` (`tools/art/splash.py`, then run it) and `kStoneCount` (`gfx/Splash.h`); `web/tools/make_splash.py` redraws the manual's cover. `tools/feature_sets.py` fails without a stone.

## Rules

- **Whole numbers only:** the kernel's includes end with `#pragma GCC poison float double`. Sines and curves are literal tables (`worlds/Q15Sine.h`).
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
- **Goldens:** `groove::testGolden` (`tests/worlds/HitGolden.h`) holds every hit of each preset exactly, 3 seeds, MISCHIEF off and at 48.
- **Two suites walk every World:** `test_world_knobs.cpp` (each detent another setting) and `test_mischief_heard.cpp`; where MISCHIEF leaves the beat in place, add the World to its `keepsBeat`.
- **Properties:** Mischief 0 with CYCLE loops exactly; rank and value depend on the inputs alone, which Energy relies on.
