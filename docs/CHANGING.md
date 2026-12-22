# Changing one thing

What to edit for each kind of change, and what tells you it is right.

**Set up once** (Linux or macOS; about 8 minutes on 4 cores, most of it the first compile). You need CMake, a C++20 compiler and Python 3.

```sh
cmake -S tests -B tests/build && cmake --build tests/build -j
python3 tools/run_tests.py tests/build -j4      # every host test, 1 to 2 minutes; add -R <name> for one
tools/check_all.sh --text                       # every check that needs no build, 5 seconds
```

Then edit, build, and run the test in the row. An edit to one `.cpp` builds in seconds; one to `Model.h` or `Ui.h` rebuilds most of it (3 minutes).

| To change | Edit | It is right when |
|---|---|---|
| What a page draws | its file in `firmware/src/gfx/pages/` (`app/PanelState.h`, `FOLLY_MODES`, says which) | `screens_golden`, `text_fit`. A changed picture lands in `golden_actual/` beside its reference |
| What a knob on a page does | the page's `bindings()` in `app/modes/`. A setting several pages turn is a row of `kBindDescs` (`app/Bindings.cpp`) and `BD` (`app/Binding.h`) | `controls`, `panel_modes`, then `screens_golden` |
| Add a page | one row of `FOLLY_MODES`; its comment says the rest | `views`, `keymap` |
| An engine's knob | its enum in `engines/<Engine>.h`; a row of `kParamDefs` and a place on a `PageDef` in the `.cpp`. Append: files store the index, and `tests/core/ids/<engine>.ids` lists them | `engines_test_<engine>`, `param_ids`, `tools/engine_presets.py check` |
| Add an engine or a World | an id in `core/Id.h`, a file, a row in the folder's `Registry.cpp`: the `add-a-kernel` skill has the rules and the tests it carries | its own test in `tests/engines` or `tests/worlds`, `core_id_lists` |
| A World's preset | its enum in `worlds/<World>.h`, a `kPreset` row in the `.cpp`, inside the bounds in `docs/KERNEL_BOUNDS.md` | `worlds_test_<world>` |
| Add an effect model | a row at the end of its list in `fx/FxModels.h`, its enum and code in `fx/Fx<Effect>.*`, its drawing in `gfx/pages/FxScene.cpp` | the build stops at each place still missing one; `fx_models` |
| A factory preset | `content/engines/presets.json`, then `python3 tools/engine_presets.py gen` | `tools/engine_presets.py check` (an `E4` line gives its loudness and the one its role wants) |
| A card | `content/deck/cards.json`, then `python3 tools/deck.py gen` | `tools/deck.py check` |
| Add a saved setting | below | `project_file_v10` |

A new engine, effect, World or card also needs something that shows it off: `tools/feature_sets.py check` says so, and `docs/PRESET_STRATEGY.md` says what.

## A saved setting

Projects from every released version must still open, so a new field goes last and an old file reads as its default.

1. Add the field to its struct in `app/Model.h`. The build stops at the pinned size: set the new one.
2. `app/ProjectFile.cpp`: write it at the **end** of its record, and read it last with the default for a file that has none. `project_file_v10` fails if either is missing or in the wrong place.
3. `sanitize()` in `app/Model.cpp`: hold it to its range. Nothing checks this for you, and a file on a card can hold any byte.

A lane's setting (`LaneHead`) takes one step in place of 2 and 3: a row at the **end** of `app/LaneBytes.h`, with its range. The file and `sanitize()` both go by that table, and the build stops if the row is missing.

## Before the pull request

`tools/check_all.sh --quick`, and `tools/arm_check.py --seed` if firmware code changed. `docs/WORKFLOW.md` has the rest.
