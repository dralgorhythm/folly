<p align="center"><img src="docs/readme/folly.gif" width="820" alt="A pen drawing of the Drumboy Pro beside a cup of tea. Its real screen is running: owls answer each other in a barn, beads fall about in a hexagon, fireflies blink over a pond, and cars bunch up on the road. The lane keys light as each one plays."></p>

<h1 align="center">Folly, a drum machine that plays small worlds</h1>

<p align="center">Free, open source custom firmware for the <a href="https://www.randomwaves.io/#drumboy-pro">Randomwaves Drumboy Pro</a> groovebox.<br>Ten tracks of drums, synths and samples, played by hand, by steps, or by worlds with rules of their own.</p>

<p align="center"><b><a href="#play-it-in-your-browser">Play it</a></b> &nbsp;&nbsp;&nbsp; <b><a href="https://www.youtube.com/watch?v=8gB-_ZrB2xg">Watch the trailer</a></b> &nbsp;&nbsp;&nbsp; <b><a href="#put-it-on-a-drumboy">Put it on a Drumboy</a></b> &nbsp;&nbsp;&nbsp; <b><a href="#add-to-it">Add to it</a></b></p>

## Worlds

A world is a generative sequencer you can watch. Each is a small scene with one habit, and it plays your lanes (tracks): every time a grain topples, a bell swings or an owl answers, you hear a hit. The **[website](https://fouronthefjord.org/folly/)** plays each of them for you.

<p align="center">
<img src="docs/readme/world-owls.png" width="32%" alt="Owls: five owls in scarves on a barn beam">
<img src="docs/readme/world-tombola.png" width="32%" alt="Tombola: beads falling in a hexagon">
<img src="docs/readme/world-fireflies.png" width="32%" alt="Fireflies: lights over a pond at night">
<img src="docs/readme/world-aftershock.png" width="24%" alt="Aftershock: a ball bouncing across a blackboard, watched by a cat">
<img src="docs/readme/world-sandpile.png" width="24%" alt="Sandpile: heaps of sand in a desert">
<img src="docs/readme/world-traffic.png" width="24%" alt="Traffic: two roads, a farm and a village">
<img src="docs/readme/world-loom.png" width="24%" alt="Loom: coloured threads on a weaver's loom">
<img src="docs/readme/world-ringing.png" width="24%" alt="Ringing: a bell tower beside its chart of changes">
<img src="docs/readme/world-constellation.png" width="24%" alt="Constellation: stars over a farmhouse">
<img src="docs/readme/world-switchyard.png" width="24%" alt="Switchyard: eight trams at the doors of a brick depot, watched by a cat">
<img src="docs/readme/world-pawnshop.png" width="24%" alt="Pawnshop: things on three shelves, and the shopkeeper at a hatch with a cat asleep under it">
</p>

Many of the rules are real ones: Kuramoto's oscillators, Omori's law of aftershocks, the Bak, Tang and Wiesenfeld sandpile, English change ringing, a catalogue of actual stars.

## The screen moves with the sound

<p align="center"><img src="docs/readme/mix.gif" width="640" alt="The mix page as a paper theatre at sunset, watched by two cats. As its knobs turn, a green hill slides to one side, mist rolls in, and the hills move with the music."></p>

This is the mix. Your lane is the hill in front: PAN leans it to one side, REVERB brings in the mist, and PUMP makes it duck every time the kick hits.

## What you can do with it

| You can | How |
|---|---|
| **Find a sound** | Ten engines, from drums and struck metal to bowed strings, grains and samples, all with the same envelope. 560 presets, 420 samples. |
| **Use your own samples** | Browse the WAV files on your SD card and hear one in the beat before you choose it. Move, rename or delete them without a computer. |
| **Plug something in** | LIVE is an engine whose sound is the line input: play it on a lane at once, chopped into a rhythm, or a bar late. |
| **Sing in key** | VOICE TUNE is pitch correction: it pulls a voice onto the song's notes, live or in a sample, and can add two more in harmony. |
| **Record it** | The line input, one lane, or all of Folly. If you never pressed record, you can still keep the last bars you played. |
| **Bend it** | Three insert effects on a lane, from a delay to a vocoder, LFOs and envelope followers on nearly any knob, then a shared delay and reverb. |
| **Wreck it** | Hold TEMP and turn a few knobs. Let go and they go back, on the beat. |
| **Keep an accident** | PRINT turns what a lane just played into steps. |
| **Play a card** | 43 performance macros. Each changes the song until you lift it. |
| **Start from something** | 38 Starters: song templates, each with a kit, chords and cards. |
| **Change your mind** | Undo, up to 256 moves back. Each song also has its last two saves. |
| **Take it with you** | One WAV, a stem for each lane, or MIDI. Or a song with its samples, to open on another Drumboy. |

## Play it in your browser

You don't need a Drumboy. **[Online Folly](https://fouronthefjord.org/folly/online.html)** runs the same C++ as the instrument, and the **[manual](https://fouronthefjord.org/folly/manual.html)** says what every key does. To run it on your own computer, see [How Folly is put together](docs/ARCHITECTURE.md).

## Put it on a Drumboy

1. **Copy your whole SD card to a computer.** That copy is your way back.
2. **Add two things** from the newest release on the [releases page](../../releases) to the top of the card: the `.bin` file and the `FOLLY` folder.
3. **Switch on**, and wait for about 20 seconds.

Read [all the steps](https://fouronthefjord.org/folly/install.html) first; they are in the download too, and they also say how to go back.

Your samples work in both. Songs and kits you made with the original firmware stay on the card, but they won't open in Folly.

## Add to it

Worlds, engines, effects, Starters, cards, kits and presets are all open collections. A new world is its rules, its drawing and a line in a list. A Starter or a kit needs no C++ at all.

- **[Contributing](CONTRIBUTING.md)**: what to bring, and what we can take.
- **[How Folly is put together](docs/ARCHITECTURE.md)**: the way round the code.
- **[Changing one thing](docs/CHANGING.md)**: what to edit, and which test says it is right.
- **[All the docs](docs/README.md)**: the panel, the sound, the pictures, the board.

If something's broken, [open an issue](../../issues/new/choose).

## Licence

Folly is free software under the [GNU GPL, version 3 or later](LICENSE), and comes with no warranty. It builds on the original Drumboy Pro firmware by Randomwaves and on Nemesis by Ulf Sandfrost, and [parts by other people](THIRD_PARTY_NOTICES.md) keep their own licences.

It is an independent project, not made or supported by Randomwaves, who make the Drumboy Pro.
