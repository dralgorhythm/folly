# An effect a lane holds

**Files:** `core/Id.h` (its id) · `fx/lane/<Effect>.cpp` (all of it, with its `EffectDesc`) · `fx/lane/LaneFx.cpp` (`kEffects`) · `tests/core/ids/lane_fx.ids` · `tests/fx/lane_fx.cpp` (its case) ·
`core/PictureId.h`, `gfx/scenes/` and `kPlaces` in `gfx/pages/SlotPage.cpp` (its place) · `tests/app/test_effect_pages.cpp`, `test_effect_scenes.cpp`, `ScreenStates.h`, `test_screen_budget.cpp` ·
LEDGER (the rows `fx.lane.<name>[.<model>]` come from the registry) · `kSlotLoads` in `board/SessionParts.cpp` (a card times it) · `content/kits/card.json` (a kit that holds it).
The shortest to copy: `fx/lane/Crush.cpp`.

## Rules

- Write only the effect, 100% wet, about as loud as what came in. WET, the order, fades, clearing its line, sleep and movers are the host's.
- State is at most `cap::kFxStateBytes`, starts as zeros and lives in DTCM. The one line (`cap::kFxLineBytes`) is SDRAM: count the places a block touches.
- `set()` runs every block while a mover turns a value: no library maths, and what is heard glides from there. The host holds every value to its range first.
- `process` gets 32 or 64 samples.
- `cost()` is refused when the board's model disagrees (`tests/qemu/lane_costs.cpp`: every model, value and preset). `lite` is a cheaper way to sound nearly the same, for the load control.
- At `-Os` a loop of small calls gets dearer: count it both ways, and name the file in the list at `firmware/CMakeLists.txt` that stays at `-O2` when it does.
