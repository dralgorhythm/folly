---
name: add-a-kernel
description: Checklist for a world, an engine or a lane effect: contract, tests, bounds, cost. Use when writing or changing anything under firmware/src/worlds/, engines/ or fx/lane/.
---

# add-a-kernel

A World proposes hits, an engine makes sound, a lane's effect changes it. Each is pure code that never touches `Project`, `Ui` or `Instrument`, and is
**a file and a row in a table**. Read the contract's header, then the page for your kind. Where they disagree, the header wins and the page gets fixed.

| Kind | Contract | Then |
|---|---|---|
| World | `worlds/World.h` | [references/world.md](references/world.md) |
| Engine | `engines/Engine.h` | [references/engine.md](references/engine.md) |
| Effect a lane holds | `fx/lane/LaneFx.h` | [references/effect.md](references/effect.md) |

An effect every lane shares is a model in `fx/FxModels.h`: `docs/CHANGING.md`.

## Every kind

- **One `.cpp` a unit.** Code added to a shared file changes GCC's inlining and slowed the old path by 2 to 14% on the M7. The builds find a new file by themselves once `cmake` has run again.
- **Its id is for ever:** a new one in `core/Id.h`, never reused or renumbered, and its knobs' indices only grow. Until main gives it a number: `docs/CHANGING.md`, "Numbers".
- **No counts.** Sizes come from `core/Capacity.h`. A named `constexpr` for a table in your own file is fine; a literal count in a loop bound fails the lint.
- **State under its cap,** with a `static_assert`. SDRAM is taken in `init` only.
- **Both targets:** never `#ifdef` behaviour between board and browser.
- **Its picture:** `docs/PLACES.md` first.

## In this order

1. **Bounds,** in the test and nowhere else, committed before the kernel. If one fails, the kernel is wrong, not the bound. A preset that sounds right and breaks one: the bound
   changes in a pull request of its own that says why, because no check sees a bound that got looser, and whoever owns that sound reviews it.
2. **The kernel,** one preset at a time, with its property tests and goldens. A golden outside its bounds fails, even the kernel's first. A kernel never emits probes: a test that
   needs the reason reads the host's trace (`core/Probe.h`).
3. **Its picture,** and a state in `tests/app/ScreenStates.h`, so that `screens_golden` and `text_fit` see it. A row in `tests/app/test_screen_budget.cpp` and in LEDGER, "Screens".
4. **Its cost:** `tools/arm_check.py` names each count the ledger lacks. Give it the row, and say what runs.
5. **Its set:** presets, a kit, a Starter (`docs/PRESET_STRATEGY.md`). `tools/feature_sets.py check` names what is missing, and the test `units` what the unit itself lacks.
6. **The browser:** `emcmake cmake -S tests -B build-kernels && cmake --build build-kernels -j4 && ctest --test-dir build-kernels` runs the same tests as WASM. CI does it too.
7. If the contract lacked something, say in the pull request what, and what you bent to fit it.
