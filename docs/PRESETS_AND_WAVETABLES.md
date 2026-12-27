# Presets and wavetables

What is on the card, who makes each file, and the rules a new one follows. The file format is `firmware/src/app/PresetFile.h`.

## Where a preset lives

A preset's number is its **id**. It never changes meaning, projects store it, and no two files may share one (`tools/check_all.sh` checks).

| Ids | Folder | Made by | What |
|---|---|---|---|
| 0-2 | in the firmware | `app/Params.cpp` | Iron Squelch, Sub Pressure, Dimension Bloom. 3-9 stay unused |
| 10-140 | `content/presets` | by hand: the file is the source | the first round of the first synth's sounds, as PRISM |
| 141-199, 207-249, 420-455, 464-484, 704-799, 880-899 | `content/engines` | `tools/engine_presets.py` from `presets.json` | the engines' factory presets: 32 or more each for DRUM, METAL, FM, MODAL, STRING, GRAIN; from 880, PRISM sounds that move by themselves |
| 200-206, 250-419, 456-463, 485-499, 600-703 | `content/synthwave`, `techno`, `synthpop`, `trance`, `ebm`, `downtempo`, `ambient`, `voice` | the same | the genre sets |
| 500-596 | `content/presets2` | the same | the second round |
| 800-879 | `content/prism` | `tools/prism_presets.py` | PRISM's own |
| 900-999 | in the firmware | `app/Params.cpp` | the engines' built-in rows. Never a card file's |
| 1000-32000 | the card only | SAVE on the panel, `tools/prs.py new` | the player's |
| 32001-32024 | `content/engines` | `tools/engine_presets.py` from `presets.json` | BOW's |
| 32025-32048 | `content/engines` | `tools/engine_presets.py` | sounds for the empty places of the shelf (short dark percussion and chords, short bright leads), none on PRISM |
| 32073-32080 | `content/engines` | `tools/engine_presets.py` | what FM's BEND, IDX HOLD and KEY IDX and METAL's VEL BRIGHT do |
| 32081-32090 | `content/engines` | `tools/engine_presets.py` | what MODAL's and STRING's BOUNCE, RISE, SCATTER and NOISE TONE do, and STRING's LET GO, WOOD and BOX |
| 32049-32599 | none yet | | the factory's second range: every new preset, once the rows above are full |
| 32600-32767 | never main's | `presets.json` in a build that is not main's | kept for a fork, or a pack that still waits for its numbers: `tools/engine_presets.py check` takes them there, and a pull request to main is refused while it holds one (`core_id_lists`) |
| 32768-65534 | none | | kept for a third range. Today's firmware reads one as no preset |

**A number never changes meaning, and is never used twice**: a song stores it. `presetOwner` (`app/PresetFile.h`) and `owner` (`tools/prs.py`) say whose a number is, and
nothing else compares (`tools/preset_owner_lint.py`). While a pack is not on main, number it from 32600 (any free ones: `docs/CHANGING.md`, "Numbers"). To get main's numbers for it, ask in its issue or pull request: whoever keeps the merge order gives out the next free ones from
32001, as many as the pack has presets, and they get a row in this table and, for `presets.json`, in `ID_BLOCKS` (`tools/engine_presets.py`). SOUNDS shows the factory's two ranges together.

**An older firmware and a number from 32001.** It passes over the file. A song with that sound plays the same, because a song holds its sounds whole, but shows no name for it. If
the older firmware then saves the song, the number is lost and so is the name, for good in that file.

**The translated ones.** They were CATHODE presets. They were translated once, and the file on the card is now its own source: change a value with
`tools/prs.py`, then run `tools/card_levels.py gen` and `tools/sound_places.py gen`. In git at `3288f8421`: the originals and the translator (`tests/ref`), and the
translations that never went on the card (`content/prism-migrated`).

**Every preset is as loud as its role asks** (`tools/card_levels.py`, `engine_presets.py trim`; targets in `content/engines/presets.json`), so stepping through a role does not
jump. Loading keeps the lane's own LEVEL and PAN.

**Every preset has a place, dark to bright and short to long** (`tools/sound_places.py`, measured on its role's phrase): two bytes in the file and the index, so
SOUNDS can order the shelf by ear. A sound the player saves takes the place of the one it was made from; one saved before places has none.

**DRIVE keeps a sound's loudness** because every sound carries how loud it runs into it: COLOUR's LOUD, in dB under full scale, no knob of its own, measured
by the same tool. 0 is not known (a song or a sound saved before 2026-12-22): one curve for all, as it played then.

**A name promises nothing the sound does not keep.** Presets that broke it were renamed (`content/data/renames.json`; `prs.py check --renamed` holds it).

`tools/make_sd_content.py <dir>` lays out the whole card. Kits are `content/kits/factory.json` (in the firmware) and `content/kits/card.json` (`tools/card_kits.py`); the
device holds the first `cap::kKitBank` (64) kit files by name.

## Adding presets without building the firmware

Copy a `.PRS` into `/MY FOLLY/PRESETS` on the card and restart. The panel's SAVE makes them; `prs.py show` and `prs.py check DIR` read them. To write one by hand:
`prs.py export FILE > my.json`, edit it, `prs.py new my.json -d DIR`.

- **The index is a cache of the folder.** `INDEX.PIX` holds 64 bytes a preset, up to 1,024, and a fingerprint of the listing (names, sizes, dates). When it matches, start-up opens no
  preset file. When it does not, every file is read once, and the index goes to the card a little later, when nothing plays (`docs/STORAGE.md`). Delete it to force that.
- **A preset's file is read when it is previewed or loaded**, into a cache of the last few.
- **A sound the player saved from CATHODE** (engine 1) is skipped as a bad file is: that engine is gone, and so is its translation at load. A song's CATHODE lane loads silent, with its values kept, as a lane of any engine this build lacks.
- **A sound brings its own movers** (MOD, W100): its waves, and VEL, VALUE, WHEEL and TOUCH, in place of the last sound's. A mover on a World or the bar is the
  song's: it stays on the lane and is not saved with a preset. In `presets.json` a preset lists them under `movers`, as a card kit does; `card_kits.py check` fails one nobody hears. A preset that has movers is 320 bytes, one that has none 256 as before.
- **Bad files are skipped, not trusted**: size, magic, version, checksum, id, engine, role, voices, name, file name. A message at start-up counts them. Two files with one id: the
  smaller file name wins. A bus error while reading writes no index, so the next start reads everything again.
- **Saving** (SHIFT + OK, three bars, on a sound page or SOUNDS): NEW takes the next of the player's numbers; REPLACE rewrites one of the player's own where it lies, through a journal, and asks twice. Not saved:
  step locks, chords, the lane's level.

## Wavetables

PRISM's WAVETABLE model reads its built-in banks, or with BANK a bank from the card: `/FOLLY/PACKS/PRISM/BANKS.NPK`, 88 banks of 64 frames x 256 samples, stored integrated and
band-limited by the engine as it reads (`audio/WaveBanks.h` has the format). `tools/bake_banks.cpp` makes the pack from `content/data/wavetables`; it is not in git, and `check_all.sh` bakes
it. A bank's id is its place in the original 200-bank catalogue and never changes. 24 fit in SDRAM at once (about 0.8 MB, taken at start-up only when the card has the pack); the
main loop loads a bank the song names, and until then, or without the pack, the lane plays the built-in bank.

The vowel banks (FORMANT, CHOIR, NASAL, THROAT and the rest) hold their peaks at fixed harmonic numbers, so the vowel moves with the note: vowel-coloured organ tones, not voices.
