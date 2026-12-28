# How Folly is put together

Where things are, and how a press becomes sound. What to edit for each kind of change: `docs/CHANGING.md`.

## One codebase, three builds

Only `main.cpp`, `board.cpp`, `Global.h`, `board/`, `codec/`, `memory/`, `audio/AudioEngine` and the MIDI sockets know the hardware; nothing else under `firmware/src` does. The rest is compiled for the board (`firmware/CMakeLists.txt`), for the
tests on your computer (`tests/CMakeLists.txt`) and for the browser (`web/CMakeLists.txt`).

## Two loops

**The audio interrupt** makes 32 samples at a time, one block ahead of what is heard, and must be done in 0.73 ms. It never waits, allocates, reads the card or draws.

**The main loop** does all the rest: keys, knobs, the screen, the card. The interrupt can stop it anywhere, so the two share data only in the ways `docs/HARDWARE_AUDIT.md` lists (rule 12).
A World lives in both: its `tick` runs in the interrupt, and its `face` is drawn in the main loop from a copy.

A hit, from its cause to the socket (`Instrument::render`, `audio/Instrument.cpp`):

1. **The sequencer** (`app/Sequencer.cpp`) moves the clock and asks what each lane plays: its own steps, a Euclid rhythm, a phrase, another lane, or a **World** (`worlds/`), which proposes hits by rules of its own.
2. Each hit becomes a note event (`core/NoteEvent.h`): when, how hard, which note. The sequencer applies the harmony (`app/Harmony.h`) and the step's own settings, and hands the instrument a `NoteStart` (`app/Sequencer.h`).
3. **An engine** (`engines/`), or the sampler (`audio/Sampler.cpp`), renders the lane's voices, and **COLOUR** (`engines/Colour.cpp`) shapes their sum: filter, drive, level, pan.
4. **The lane's three effects** (`fx/lane/`) follow, then its fader and its sends.
5. **The mix** (`fx/FxSection.h`): PUMP pushes lanes down under a kick, the two shared effects come back in, then the filter over everything, EQ, COMP, and last the limiter.
6. **The governor** (`cost/Governor.h`) watches how long that took. Too near the limit, it takes something small away: a cheaper amp, an old tail.

A press or a turn goes the other way round:

1. `board/Input.cpp`, or the browser's `web/src/web_api.cpp`, tells `app/Ui.cpp`.
2. The page on show, a **mode** (`app/modes/`), decides what it means and changes the song, a `Project` (`app/Model.h`).
3. A change that should land on the bar line waits in a queue (`app/Landings.h`) until the sequencer gets there.
4. The page is drawn again (`gfx/pages/`) as a list of shapes. Only the tiles that changed are sent to the screen (`board/Lcd.cpp`).

## Where things are

| Folder | What is in it |
|---|---|
| `firmware/src/core` | the small types everything shares: ticks, notes, ids, how many there are of each thing |
| `firmware/src/app` | the song and everything done to it: sequencer, harmony, cards, UNDO, files. `modes/`: what the keys and knobs do on each page |
| `firmware/src/worlds`, `engines`, `fx/lane` | the open collections: a file each, and a row in the folder's registry |
| `firmware/src/audio`, `fx`, `cost` | the instrument round them: voices, sampler, mix, load control |
| `firmware/src/gfx`, `views` | drawing: `pages/` a file a page, `scenes/` the places behind the sounds and effects, `views/` the page a World is drawn on |
| `firmware/src/lean`, `perf` | the fast maths the engines use, and the counter that times them |
| `firmware/src/board`, `memory`, `codec`, `midi`, `storage` | the Drumboy itself: screen, keys, card, sockets |
| `firmware/platform`, `firmware/dsp` | other people's code: ST's drivers and FatFs; the amp and reverb cores inherited from Nemesis |
| `content` | what ships as data: presets, kits, cards, Starters, phrases, sample packs, pictures |
| `tests` | by the same names as `firmware/src`. `play/` plays whole songs, `app/golden/` holds a picture of every screen, `qemu/` counts the board's instructions. |
| `tools` | scripts: `tools/README.md`. `tools/art` paints the places |
| `web` | the browser build (`src/`), the website (`www/`), the player's manual (`manual/`), the scripts of its films (`film/`) |

## Adding instead of changing

A World, an engine or an effect is **a file and a row in a table**. The row says its name, its knobs, how much memory it takes and what it costs. The pages, the
file format and the browser read that row.

| To see how | Read | Then |
|---|---|---|
| a World is built | `worlds/World.h`, the contract; `worlds/Fireflies.cpp`, a short one; `worlds/FirefliesFace.cpp`, its drawing | `tests/worlds/test_fireflies.cpp` |
| an engine is built | `engines/Engine.h`; `engines/Drum.cpp`, a short one | `tests/engines/test_drum.cpp` |
| an effect is built | `fx/lane/LaneFx.h`; `fx/lane/Crush.cpp`, the shortest | `tests/fx/lane_fx.cpp` |
| a place is painted | `docs/PLACES.md`; `tools/art/README.md` | `tests/build/film`, which films a page |

**A row grows at its end.** From the first release on, every struct in a contract header that a unit fills or is handed (the rows `WorldDesc`, `EngineDesc` and `EffectDesc`, what they are made of,
such as `ParamDef`, `PageDef`, `WorldKnob` and the presets, and what the host passes, such as `WorldIn`, `FaceIn`, `HitCtx`, `ModIn`, `Song` and `Place`) gains a member only as the last one, with a
default that means "as before", and no member is moved, retyped or removed. Rows are written by position, so this is what keeps a unit compiling and meaning the same.
The exception is a part its header marks **provisional**: one unit uses it so far, and the second may still change it.

What a unit is promised, and what it must never do, stands at the head of its contract. Three rules surprise people: a World uses whole numbers only, so that it plays the same
everywhere; nothing in the audio interrupt allocates; and an id, once given, is never changed or used again, because songs store it.

## Seeing it run

- **In a browser.** These four commands, then open <http://localhost:8765/online.html>. `tools/ci_emsdk.sh` fetches the Emscripten CI uses.

  ```sh
  tools/ci_emsdk.sh && . .emsdk/emsdk_env.sh      # the WebAssembly compiler, kept in .emsdk
  emcmake cmake -S web -B build-web && cmake --build build-web -j4
  python3 web/tools/make_data.py                  # the sounds
  python3 web/serve.py
  ```

- **On your computer, without a browser.** `tests/build/render_screens` draws screens, `tests/build/film` films a page as it plays, and `tests/build/play/play_run` plays a script of presses.
- **On a Drumboy.** `docs/BOARD_TESTING.md`, Tier 0: a build goes on by SD card, and the original firmware comes back the same way.
