# Presets and wavetables

What is on the card, who makes each file, and the rules a new one follows. The file format is `firmware/src/app/PresetFile.h`.

## Where a preset lives

A preset's number is its **id**. It never changes meaning, projects store it, and no two files may share one (`tools/check_all.sh` checks).

| Ids | Folder | Made by | What |
|---|---|---|---|
| 0-2 | in the firmware | `app/Params.cpp` | Iron Squelch, Sub Pressure, Dimension Bloom. 3-9 stay unused |
| 10-140 | `content/presets` | `tools/gen_presets.py` | the first round, translated to PRISM |
| 141-199, 207-249, 420-455, 464-484, 704-799, 880-899 | `content/engines` | `tools/engine_presets.py` from `presets.json` | the engines' factory presets: 32 or more each for DRUM, METAL, FM, MODAL, STRING, GRAIN; from 880, PRISM sounds that move by themselves |
| 200-206, 250-419, 456-463, 485-499, 600-703 | `content/synthwave`, `techno`, `synthpop`, `trance`, `ebm`, `royksopp`, `delerium`, `voice` | `tools/genre_presets.py` | the genre sets, translated to PRISM |
| 500-596 | `content/presets2` | `tools/cut_more.py` | the second round, translated to PRISM |
| 800-879 | `content/prism` | `tools/prism_presets.py` | PRISM's own |
| 900-999 | in the firmware | `app/Params.cpp` | the engines' built-in rows. Never a card file's |
| 1000- | the card only | SAVE on the panel, `tools/prs.py new` | the player's |

**The translated ones.** They were CATHODE presets. The originals are `tests/ref/content`, still made by the generators above from the ratings and votes in
`content/data`. `tools/cathode_migrate.py` translates them (`content/prism-migrated`, with a report and a grade each) and `tools/cathode_swap.py` puts those that pass
on the card. So a translated preset is changed by its original or the translator, never by hand.

**Every preset is as loud as its role asks** (`tools/card_levels.py`, `engine_presets.py trim`; targets in `content/engines/presets.json`), so stepping through a role does not
jump. Loading keeps the lane's own LEVEL and PAN.

**Every preset has a place, dark to bright and short to long** (`tools/sound_places.py`, measured on its role's phrase): two bytes in the file and the index, so
SOUNDS can order the shelf by ear. A sound the player saves takes the place of the one it was made from; one saved before places has none.

**DRIVE keeps a sound's loudness** because every sound carries how loud it runs into it: COLOUR's LOUD, in dB under full scale, no knob of its own, measured
by the same tool. 0 is not known (a song or a sound saved before 2026-12-22): one curve for all, as it played then.

**A name promises nothing the sound does not keep.** 83 presets were renamed for that (`content/data/renames.json`; `prs.py check --renamed` holds it).

`tools/make_sd_content.py <dir>` lays out the whole card. Kits are `content/kits/factory.json` (in the firmware) and `content/kits/card.json` (`tools/card_kits.py`); the
device holds the first 16 kit files by name.

## Adding presets without building the firmware

Copy a `.PRS` into `/MY FOLLY/PRESETS` on the card and restart. The panel's SAVE makes them; `prs.py show` and `prs.py check DIR` read them. To write one by hand:
`prs.py export FILE > my.json`, edit it, `prs.py new my.json -d DIR`.

- **The index is a cache of the folder.** `INDEX.PIX` holds 64 bytes a preset, up to 1,024, and a fingerprint of the listing (names, sizes, dates). When it matches, start-up opens no
  preset file. When it does not, every file is read once and the index goes to the card with the next save (`docs/STORAGE.md`). Delete it to force that.
- **A preset's file is read when it is previewed or loaded**, into a cache of the last few.
- **A sound the player saved from CATHODE** (engine 1, id from 1000) reads as the PRISM sound nearest to it, trimmed for level (`app/OldSynth.h`, as an old song's lanes are).
- **A sound brings its own movers** (MOD, W100): its waves, and VEL, VALUE, WHEEL and TOUCH, in place of the last sound's. A mover on a World or the bar is the
  song's: it stays on the lane and is not saved with a preset. In `presets.json` a preset lists them under `movers`, as a card kit does; `card_kits.py check` fails one nobody hears. A preset that has movers is 320 bytes, one that has none 256 as before.
- **Bad files are skipped, not trusted**: size, magic, version, checksum, id, engine, role, voices, name, file name. A message at start-up counts them. Two files with one id: the
  smaller file name wins. A bus error while reading writes no index, so the next start reads everything again.
- **Saving** (SHIFT + OK on a sound page or SOUNDS): NEW takes the next id from 1000; REPLACE rewrites one of the player's own (from 1000) where it lies, through a journal, and asks twice. Not saved:
  step locks, chords, the lane's level.

## Wavetables

PRISM's WAVETABLE model reads its built-in banks, or with BANK a bank from the card: `/FOLLY/PACKS/PRISM/BANKS.NPK`, 88 banks of 64 frames x 256 samples, stored integrated and
band-limited by the engine as it reads (`audio/WaveBanks.h` has the format). `tools/bake_banks.cpp` makes the pack from `content/data/wavetables`; it is not in git, and `check_all.sh` bakes
it. A bank's id is its place in the original 200-bank catalogue and never changes. 24 fit in SDRAM at once (about 0.8 MB, taken at start-up only when the card has the pack); the
main loop loads a bank the song names, and until then, or without the pack, the lane plays the built-in bank.

The vowel banks (FORMANT, CHOIR, NASAL, THROAT and the rest) hold their peaks at fixed harmonic numbers, so the vowel moves with the note: vowel-coloured organ tones, not voices.
