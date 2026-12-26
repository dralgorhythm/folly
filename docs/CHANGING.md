# Changing one thing

What to edit for each kind of change, and what tells you it is right.

**Set up once** (Linux or macOS; about 8 minutes on 4 cores, most of it the first compile). You need CMake, a C++17 compiler, zlib and Python 3
(on Ubuntu or Debian: `apt install cmake g++ zlib1g-dev python3`; a Mac's own tools have zlib). The checks also need Node 22 or later (nodejs.org; Ubuntu's own is older).
Have Ninja and ccache too if you can: with ccache, what was compiled once in this folder is not compiled again, even after you switch branches. What each tool is for: `tools/README.md`.

```sh
cmake -S tests -B tests/build && cmake --build tests/build -j4   # as many at once as you have cores: a bare -j starts hundreds, and runs out of memory
python3 tools/run_tests.py tests/build -j4      # every host test, about 3 minutes; add -R <name> for one
tools/check_all.sh --text                       # every check that needs no build, 5 seconds
```

Then edit, build, and run the test in the row. An edit to one `.cpp` builds in seconds; one to `Model.h` or `Ui.h` rebuilds most of it (3 minutes).

| To change | Edit | It is right when |
|---|---|---|
| A place behind a World, an engine or an effect | `docs/PLACES.md` first. The picture: its painter in `tools/art` and the loop in `tools/art/README.md`. What moves in it: `worlds/<World>Face.cpp`, or its file in `gfx/scenes/` | `screens_golden`, `screen_budget`, and a film of it (`tests/build/film`) |
| What a page draws | its file in `firmware/src/gfx/pages/` (`app/PanelState.h`, `FOLLY_MODES`, says which) | `screens_golden`, `text_fit`. A changed picture lands in `golden_actual/` beside its reference |
| What a knob on a page does | the page's `bindings()` in `app/modes/`. A setting several pages turn is a row of `kBindDescs` (`app/Bindings.cpp`) and `BD` (`app/Binding.h`) | `controls`, `panel_modes`, then `screens_golden` |
| Add a page | one row of `FOLLY_MODES`; its comment says the rest | `views`, `keymap` |
| An engine's knob | its enum in `engines/<Engine>.h`; a row of `kParamDefs` and a place on a `PageDef` in the `.cpp` (a second page of the same key can lie behind the first: `behind`). Append: files store the index, and `tests/core/ids/<engine>.ids` lists them | `engines_test_<engine>`, `param_ids`, `tools/engine_presets.py check` |
| An engine's listen point | a row of `listen` in its `kDesc` (`engines/Engine.h` `ListenPoint`), after those it has. Append: a mover stores the index and a content file the name, and `tests/core/ids/points.ids` lists them | `engines_test_<engine>`, `engines_test_listen_law` |
| Add an engine, a World or an effect a lane can hold | an id in `core/Id.h` (which one: "Numbers", below), a file, a row in the folder's `Registry.cpp` (effects: `kEffects` in `fx/lane/LaneFx.cpp`): the `add-a-kernel` skill has the rules and the tests it carries. Its place on the screen is a second row, by its id, in a second table: an engine's in `gfx/scenes/Scenes.cpp`, an effect's in `kPlaces` (`gfx/pages/SlotPage.cpp`); a World's is the `face` in its own row. Without one it plays all the same: an effect's page shows the empty place, an engine's pages their knobs and no scene. A knob that waits for another, or changes its name, says so in the engine's row (`needs`, `nameNow`). An engine that plays samples is also named in `playsSample()` (`core/Id.h`), which the model reads because it links no registry | `units` (it names what a new engine or World still lacks), its own test in `tests/engines`, `tests/worlds` or `tests/fx/lane_fx.cpp`, `core_id_lists`; `grain_samples` (it fails while `playsSample()` and the engines' rows disagree) |
| A picture that is no unit (a place, an effect's scene) | a number in `core/PictureId.h`: on main above every id there and in `core/Id.h`, in a build of your own one of the kept ones ("Numbers", below); its file in `tests/board/backdrops` by the same name, and a row in `web/src/PictureNames.h` | `core_id_lists` |
| A World's preset | its enum in `worlds/<World>.h`, a `kPreset` row in the `.cpp`, inside the bounds in `tests/worlds/<World>Bounds.h` | `worlds_test_<world>` |
| Add a model to a shared effect (SHIFT + FX: DELAY, REVERB, CHORUS) | a row at the end of its list in `fx/FxModels.h`, its enum and code in `fx/Fx<Effect>.*`, its drawing in `gfx/pages/FxScene.cpp` | the build stops at each place still missing one; `fx_models` |
| A factory preset | `content/engines/presets.json` (its number: "Numbers", below), then `python3 tools/engine_presets.py gen` | `tools/engine_presets.py check` (an `E4` line gives its loudness and the one its role wants) |
| A card | `content/deck/cards.json`, then `python3 tools/deck.py gen` | `tools/deck.py check` |
| Add a Starter | `docs/SONGWRITING.md` first. Then a card with a `brief` at the end of `content/deck/cards.json` (the header of `tools/starters.py` explains every field); then `tools/deck.py gen` and `tools/starters.py gen`, which also writes how many there are (`cap::kStarters`): the card is the one thing written by hand | `tools/starters.py check`, `starters` (it breaks, builds and peaks), then `screens_golden` for the list on PROJECTS |
| A kit for the card | how it plays: `docs/SONGWRITING.md`. `content/kits/card.json`, then `tools/card_kits.py trim` | `tools/card_kits.py check` |
| A sample pack | `content/packs/<NAME>/src/samples.json`, then `tools/sample_pack.py build content/packs/<NAME>`; a row in `THIRD_PARTY_NOTICES.md` | `tools/sample_pack.py check` |
| Add a saved setting | below | `project_file_v10` |

A new engine, effect, World or card also needs something that shows it off: `tools/feature_sets.py check` says so, and `docs/PRESET_STRATEGY.md` says what.

## Numbers

A song stores the number of each thing it uses, so a number never changes meaning and is never used twice. That only holds if two builds can never give one number to two different things.

| List | Main's numbers | For a build that is not main's |
|---|---|---|
| Units (`core/Id.h`) and pictures (`core/PictureId.h`), one run of numbers | 1 to 999: the next free one | 20000 to 20999 |
| Factory presets (`content/engines/presets.json`) | the blocks in `docs/PRESETS_AND_WAVETABLES.md` | 32600 to 32767 |
| Cards and Starters (`content/deck/cards.json`) | 1 to N, the next one: a card of main's lies on the place of its number | 10000 to 10999, after main's cards |

**While your work is not on main, take any number from the last column.** Pick one at random, so that two people seldom pick the same. That goes for a fork you keep and for a branch you mean
to send us. Every check passes with it on your machine and in your fork. A pull request to main is refused while it holds one (`core_id_lists`, `tools/deck.py check`): ask for main's numbers
in the pull request, and a maintainer gives you the next free ones. Once your unit is on main, your build takes main's number for it: the check lets a name move from a kept number
to one of main's, and no other way.

CI tells main from a build of your own by whether the repository is a GitHub fork. A copy pushed afresh to a new repository is taken for main there, and its CI refuses a kept number: make it a fork.

**What a kept number costs.** A song saved with it holds that number. A build without your unit opens the song, keeps the unit's settings and plays without it. When your work is merged it has
main's number, and a song saved with the old one does not follow: there is no table of old numbers. Choose the unit again in the songs you want to keep. A preset costs less: a song holds its sounds whole, so only the sound's name is lost.

- 1000 to 1999 and 21000 to 21999 are no unit's: a scene's figures are the picture file numbered its unit + 1000 (`gfx/Cast.h`).
- A card or a Starter of your own goes after main's in `cards.json`, in any order among your own. Its key (`M31`) is not stored anywhere and changes when main gives it a number.
  A Starter needs the rest of its row too ("Add a Starter", above: its phrases, and `tools/starters.py gen`). When you merge main in and it brought new cards, they land after yours: move yours
  back to the end and give them the next free keys.
- Lists stored by position have none either: the enums and tables named in `tests/core/check_ids.py` (a lane's source, a scale, a loop's length ...), and the knobs of an engine that is main's (`tests/core/ids`). A new entry goes at the end of its list, and comes to main first: `core_id_lists` refuses one put in the middle, and a row of main's that changed.

`tools/id_ranges.py` holds the ranges for the checks.

## What it may cost

`docs/PERFORMANCE.md` says what is left today and how sure that is; `docs/LEDGER.md` holds the limits and the reasons; the `embedded-perf` skill, how to write to them.

| Budget | Limit | Read it with |
|---|---|---|
| Processor, a voice | 1.4 units (u) for an average voice. The board has about 32 u (`cost::kVoiceBudget`) for everything that sounds together: voices, COLOUR on each busy lane, and the effects | An engine says its own in `cost()`; `arm_check.py` holds it to the emulator. An effect or a sampler voice is a line in `cost/CostTable.h`. `run_tests.py tests/build -R starters` prints every Starter's total |
| Processor, a block | a row's own count plus 3%, and never over its ceiling (LEDGER, "Kernels" and "Kernel ceilings") | `arm_check.py` |
| Flash | the floor and the growth a pull request may add (LEDGER, "Regions"). For scale, linked on 2026-12-22: an engine 6 to 11 KB (PRISM 36), a World 3 to 8, an engine's scene 3 to 6 | the FLASH line of `arm_check.py` |
| Fast memory | `cap::kVoiceBytes` a voice, `cap::kPatchBytes` a sound, `cap::kWorldBytes` a World (`core/Capacity.h`) | the unit's own test fails over it |
| Screen | the view's row in LEDGER, "Screens", in tiles a frame while playing | `run_tests.py tests/build -R screen_budget` |
| Places | `cap::kStarters` is always the number there are: `tools/starters.py gen` writes it. Every page key has its pages, three faces at most by preference (`cap::kFacesPerKey`) | the build, `views`, `keymap` |

Over a limit, make it cheaper first. Raising one takes the reason in the pull request, and a kernel ceiling is the integrator's to raise.

## A saved setting

Projects from every released version must still open, so a new field goes last and an old file reads as its default.

1. Add the field to its struct in `app/Model.h`. The build stops at the pinned size: set the new one.
2. `app/ProjectFile.cpp`: write it at the **end** of its record, and read it last with the default for a file that has none. `project_file_v10` fails if either is missing or in the wrong place.
3. `sanitize()` in `app/Model.cpp`: hold it to its range. Nothing checks this for you, and a file on a card can hold any byte.

A lane's setting (`LaneHead`) takes one step in place of 2 and 3: a row at the **end** of `app/LaneBytes.h`, with its range. The file and `sanitize()` both go by that table, and the build stops if the row is missing.

## Before the pull request

`tools/check_all.sh --quick`, and `tools/arm_check.py --seed` if firmware code changed. `docs/WORKFLOW.md` has the rest.
