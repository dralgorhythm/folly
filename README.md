<p align="center"><img src="docs/readme/folly.gif" width="820" alt="A pen drawing of the Drumboy Pro beside a cup of tea. Its real screen is running: owls answer each other in a barn, beads fall about in a hexagon, fireflies blink over a pond, and cars bunch up on the road. The lane keys light as each one plays."></p>

<h3 align="center">A drum machine that plays small worlds.</h3>

<p align="center">Free, open source firmware for the <a href="https://github.com/Randomwaves/Drumboy-Pro">Drumboy Pro</a>.<br>Ten lanes, played by hand, by steps, or by worlds with rules of their own.</p>

<p align="center"><b><a href="https://fouronthefjord.org/folly/online.html">Play online</a></b> &nbsp;&nbsp;&nbsp; <b><a href="#put-it-on-yours">Put it on yours</a></b> &nbsp;&nbsp;&nbsp; <b><a href="#add-one">Add a world</a></b></p>

## Worlds

A world is a neighbour with one habit. It runs by itself, and what happens there is your rhythm. When a grain topples, a bell swings or an owl answers, a lane plays. Switchyard has no notes of its own: it sends out the steps you wrote as trams, in another order.

<p align="center">
<a href="https://fouronthefjord.org/folly/#owls"><img src="docs/readme/world-owls.png" width="32%" alt="Owls: five owls in scarves on a barn beam"></a>
<a href="https://fouronthefjord.org/folly/#tombola"><img src="docs/readme/world-tombola.png" width="32%" alt="Tombola: beads falling in a hexagon"></a>
<a href="https://fouronthefjord.org/folly/#fireflies"><img src="docs/readme/world-fireflies.png" width="32%" alt="Fireflies: lights over a pond at night"></a>
<a href="https://fouronthefjord.org/folly/#aftershock"><img src="docs/readme/world-aftershock.png" width="32%" alt="Aftershock: a ball bouncing across a blackboard, watched by a cat"></a>
<a href="https://fouronthefjord.org/folly/#sandpile"><img src="docs/readme/world-sandpile.png" width="32%" alt="Sandpile: heaps of sand in a desert"></a>
<a href="https://fouronthefjord.org/folly/#traffic"><img src="docs/readme/world-traffic.png" width="32%" alt="Traffic: two roads, a farm and a village"></a>
<a href="https://fouronthefjord.org/folly/#loom"><img src="docs/readme/world-loom.png" width="24%" alt="Loom: coloured threads on a weaver's loom"></a>
<a href="https://fouronthefjord.org/folly/#ringing"><img src="docs/readme/world-ringing.png" width="24%" alt="Ringing: a bell tower beside its chart of changes"></a>
<a href="https://fouronthefjord.org/folly/#constellation"><img src="docs/readme/world-constellation.png" width="24%" alt="Constellation: stars over a farmhouse"></a>
<a href="https://fouronthefjord.org/folly/#switchyard"><img src="docs/readme/world-switchyard.png" width="24%" alt="Switchyard: eight trams at the doors of a brick depot, watched by a cat"></a>
</p>

Many of the rules are real ones: Kuramoto's oscillators, Omori's law of aftershocks, the Bak, Tang and Wiesenfeld sandpile, English change ringing, a catalogue of actual stars.

## The screen moves with the sound

<p align="center"><img src="docs/readme/mix.gif" width="640" alt="The mix page as a paper theatre at sunset, watched by two cats. As its knobs turn, a green hill slides to one side, mist rolls in, and the hills move with the music."></p>

This is the mix. The lane you picked is the hill in front, and the other nine are one far ridge. PAN leans your hill to one side, REVERB brings in the mist, and with PUMP it bows each time the kick comes.

## What you can do with it

| You can | How |
|---|---|
| **Find a sound** | Nine engines, from drums and struck metal to bowed strings, grains and samples. 552 presets, 420 samples. |
| **Bend it** | Three effects on a lane, then an echo and a room for all ten. |
| **Wreck it** | Hold TEMP and turn a few knobs. Let go, and you are home on the beat. |
| **Keep an accident** | PRINT turns what a lane just played into steps. |
| **Play a card** | 43 of them. Each changes one rule of the song, and lifts off again. |
| **Start from something** | 35 Starters: unfinished songs, each with a kit, chords and cards. |
| **Change your mind** | Undo, up to 256 moves back. |
| **Take it with you** | One WAV, a stem for each lane, or MIDI. |

## Put it on yours

About ten minutes, with a computer that can read the SD card.

1. **Copy the whole card** to your computer. It is your way back: the installer deletes the original firmware file.
2. **Add two things** from the [latest release](../../releases/latest) to the top of the card: the `.bin` file and the `FOLLY` folder.
3. **Switch on** and wait about twenty seconds.

Songs and drumkits made with the original firmware don't open in Folly. They stay on the card, and your samples work in both.

Read [all the steps](https://fouronthefjord.org/folly/install.html) first; they are in the download too. They also say how to go back. Then the [manual](https://fouronthefjord.org/folly/manual.html) has every key and knob.

## Under the hood

The same C++ runs on the board and, as WebAssembly, in the browser. The board makes sound 32 samples at a time, so everything you hear is worked out in 0.73 milliseconds or it is late.

| Measured on the board | Before | Now |
|---|---:|---:|
| Late blocks in a minute, every song knob and the pedal turning at once | 1,925 | 0 |
| The demo song's share of the processor, average | 31.8% | 24.8% |
| The reverb's share of the processor | 11.6% | 4.7% |

"Before" is mostly our own earlier work. [What changed, and how](docs/IMPROVEMENTS.md) has the rest, with the ideas that failed.

You don't need a Drumboy to work on it. The tests play whole songs, turn the knobs and film the screens on your computer. You need CMake, a C++17 compiler, zlib and Python 3 (on Ubuntu or Debian: `apt install cmake g++ zlib1g-dev python3`):

```sh
cmake -S tests -B tests/build && cmake --build tests/build -j4
python3 tools/run_tests.py tests/build -j4
```

## Add one

Worlds, engines, effects, Starters, cards, kits and presets are all open collections. A new world is its rules, its drawing and one line in a list: the clock comes in, your rules run, hits go out.

**[How Folly is put together](docs/ARCHITECTURE.md)** shows the way round the code. **[How to add one](docs/CHANGING.md)** says what to edit for each kind, and which test tells you it is right. [CONTRIBUTING](CONTRIBUTING.md) says what we can take.

<details>
<summary>More for builders</summary>

- `tools/check_all.sh` runs everything: the host tests, the ARM build, and the website in headless Chrome. The firmware needs the Arm GNU toolchain (on the PATH, or `ARM_GNU_ROOT`; on Ubuntu or Debian `apt install gcc-arm-none-eabi`), and the web version needs Emscripten.
- [How a change goes in](docs/WORKFLOW.md), and [how a release is made](docs/RELEASE.md).
- [Flashing a board](docs/BRINGUP.md), and [what only the board can prove](docs/BOARD_TESTING.md).
- [What it may cost](docs/PERFORMANCE.md), in time and memory.
- A comment that cites `design L12` or `design 14.3` means a row of [docs/DESIGN.md](docs/DESIGN.md).

</details>

## Thanks, and the licence

Folly is based on Nemesis by Ulf Sandfrost, and is free software under the [GNU GPL, version 3 or later](LICENSE). Parts by other people keep [their own licences](THIRD_PARTY_NOTICES.md). It comes with no warranty of any kind, so keep a copy of your card.

It is an independent project, not made or supported by Randomwaves, who make the Drumboy Pro.
