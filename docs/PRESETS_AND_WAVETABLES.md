# Presets and wavetables

The file format is `firmware/src/app/PresetFile.h`.

## Where a preset lives

A preset's number is its **id**. Songs store it, so it never changes meaning and is never used twice (`tools/check_all.sh` checks).

| Ids | Folder | Made by | What |
|---|---|---|---|
| 0-2 | in the firmware | `app/Params.cpp` | Iron Squelch, Sub Pressure, Dimension Bloom. 3-9 stay unused |
| 10-140 | `content/presets` | by hand: the file is the source | the first round, on PRISM |
| 141-199, 207-249, 420-455, 464-484, 704-799, 880-899 | `content/engines` | `tools/engine_presets.py` from `presets.json` | the engines' factory presets: 32 or more each for DRUM, METAL, FM, MODAL, STRING, GRAIN; from 880, PRISM sounds that move by themselves |
| 200-206, 250-419, 456-463, 485-499, 600-703 | `content/synthwave`, `techno`, `synthpop`, `trance`, `ebm`, `downtempo`, `ambient`, `voice` | the same | the genre sets |
| 500-596 | `content/presets2` | the same | the second round |
| 800-879 | `content/prism` | `tools/prism_presets.py` | PRISM's own |
| 900-999 | in the firmware | `app/Params.cpp` | the engines' built-in rows. Never a card file's |
| 1000-19999 | the card only | SAVE on the panel, `tools/prs.py new` | the player's |
| 20000-25999 | the card only | SAVE on a sampler lane, or on a sample in SOUNDS or FILES | the player's, a sample with its knobs |
| 26000-32000 | the card only | SAVE on a LIVE lane | the player's, on LIVE. Above a sampler's, as 1.1 and 1.2 list LIVE's sounds and not a sampler's, and number on from the largest they list. Those kept by 1.1 and 1.2 lie among the 1000s |
| 32001-32024 | `content/engines` | `tools/engine_presets.py` from `presets.json` | BOW's |
| 32025-32048 | `content/engines` | `tools/engine_presets.py` | sounds for the empty places of the shelf (short dark percussion and chords, short bright leads), none on PRISM |
| 32073-32080 | `content/engines` | `tools/engine_presets.py` | what FM's BEND, IDX HOLD and KEY IDX and METAL's VEL BRIGHT do |
| 32081-32090 | `content/engines` | `tools/engine_presets.py` | what MODAL's and STRING's BOUNCE, RISE, SCATTER and NOISE TONE do, and STRING's LET GO, WOOD and BOX |
| 32113-32120 | `content/engines` | `tools/engine_presets.py` | what ENVELOPE does on DRUM, METAL, MODAL and STRING: gated, swelling, caught and shaved sounds |
| 32049-32599 | none yet | | the factory's second range: every new preset, once the rows above are full |
| 32600-32767 | never main's | `presets.json` in a build that is not main's | kept for a fork, or a pack that still waits for its numbers: `tools/engine_presets.py check` takes them there, and a pull request to main is refused while it holds one (`core_id_lists`) |
| 32768-65534 | none | | kept for a third range. Today's firmware reads one as no preset |

`presetOwner` (`app/PresetFile.h`) and `owner` (`tools/prs.py`) say whose a number is, and nothing else compares (`tools/preset_owner_lint.py`). While a pack is not on main, number it from 32600 (any free ones: `docs/CHANGING.md`, "Numbers").
Ask for main's numbers in its pull request: a maintainer gives you the next free ones from 32001, and they get a row in this table and, for `presets.json`, in `ID_BLOCKS` (`tools/engine_presets.py`).

**An older firmware and a number from 32001.** It passes over the file. A song with that sound plays the same but shows no name for it, and loses the number if the older firmware saves it.

**To change a value in `content/presets`**, use `tools/prs.py`, then run `tools/card_levels.py gen` and `tools/sound_places.py gen`.

**Every preset is as loud as its role asks** (`tools/card_levels.py`, `engine_presets.py trim`; targets in `content/engines/presets.json`). Loading keeps the lane's own LEVEL and PAN.

**Every preset has a place, dark to bright and short to long** (`tools/sound_places.py`, measured on its role's phrase): two bytes in the file and the index, so SOUNDS can order the shelf by ear. A sound the player saves takes the place of the one it was made from.

**DRIVE keeps a sound's loudness** because every sound carries how loud it runs into it: COLOUR's LOUD, in dB under full scale, no knob of its own, measured by the same tool. 0: not known.

**A name promises nothing the sound does not keep** (`content/data/renames.json`; `prs.py check --renamed` refuses the old names).

`tools/make_sd_content.py <dir>` lays out the whole card. Kits are `content/kits/factory.json` (in the firmware) and `content/kits/card.json` (`tools/card_kits.py`); the device holds the first `cap::kKitBank` (65) kit files by name.

## Adding presets without building the firmware

Copy a `.PRS` into `/MY FOLLY/PRESETS` on the card and restart. The panel's SAVE makes them; `prs.py show` and `prs.py check DIR` read them. To write one by hand: `prs.py export FILE > my.json`, edit it, `prs.py new my.json -d DIR`.

- **The index is a cache of the folder.** `INDEX.PIX` holds 64 bytes a preset, up to 1,024, and a fingerprint of the listing (names, sizes, dates). When it does not match, every file is read once and the index is written later (`docs/STORAGE.md`). Delete it to force that.
- **A sound brings its own movers** (MOD): its waves, and VEL, VALUE, WHEEL and TOUCH, in place of the last sound's. A mover on a World or the bar is the song's: it stays on the lane and is not saved with a preset. In `presets.json` a preset lists them under `movers`, as a card kit does; `card_kits.py check` fails one nobody hears.
  A preset that has movers is 320 bytes, one that has none 256.
- **Bad files are skipped, not trusted**: size, magic, version, checksum, id, engine, role, voices, name, file name. A message at start-up counts them. A sound for an engine this build lacks (CATHODE was 1) is skipped the same way. Two files with one id: the smaller file name wins. A bus error while reading writes no index, so the next start reads everything again.
- **A sampler lane's sound** is the same file with the sampler as its engine: its 56 knobs and MASTER, a byte each, then the sample's name as a song has it. The SLICE page is left at its defaults, as slices are the song's. A Folly from before 1.3
  skips the file, and as these numbers are their own range, it gives none of them to a new sound.
- **YOURS**, left of ALL on SOUNDS' first knob, lists the player's own on any lane, the newest first; loading one brings its engine. Deleting takes the `.PRS` and never the WAV; no song loses anything, as a song holds a sound's values. The last one
  deleted is kept in memory, and UNDO writes it again under its number.
- **Saving** (PRINT + OK, on a sound page or SOUNDS): NEW takes the next of the player's numbers; REPLACE rewrites one of the player's own where it lies, through a journal, and asks twice. Not saved: step locks, chords, the lane's level.

## Wavetables

PRISM's WAVETABLE model reads its built-in banks, or with BANK a bank from the card: `/FOLLY/PACKS/PRISM/BANKS.NPK`, 88 banks of 64 frames x 256 samples, stored integrated and band-limited by the engine as it reads (`audio/WaveBanks.h` has the format).
`tools/bake_banks.cpp` makes the pack from `content/data/wavetables`; it is not in git, and `check_all.sh` bakes it. A bank's id never changes. 24 fit in SDRAM at once (about 0.8 MB, taken at start-up only when the card has the pack);
the main loop loads a bank the song names, and until then, or without the pack, the lane plays the built-in bank.

The vowel banks (FORMANT, CHOIR, NASAL, THROAT and the rest) hold their peaks at fixed harmonic numbers, so the vowel moves with the note.
