# Flash space `DBOY_PACKED_MORE`: the panel, and the code for the card's files, packed in flash and run from SDRAM

**Waits for:** K12, #1176

**Check:** Both parts are in K12's first build, and each has its own numbers and its own way back. `K12A`, with the option off, plays `moves` and `views` again for the panel. K11's first build has an older form of the panel, so its verdict against K11A is the first answer for that; no card has played the files' part. On K12: `moves` (songs loaded, saved, undone and presets scrolled while playing), `views` with a knob turning, the demo and the full mix. By hand, 5 minutes: fast keys and knobs, save, load, UNDO held and pressed often, a kit and a sample from the card

**Pass:** The panel (`Ui*.cpp`, what the option packs): `overruns`, `late_blocks` and `block_gap_us_max` no worse than `K12A`'s in the runs both have (by the model a hold is at most 10 us longer); `frame_us_max` at most 1,000 above; keys and knobs as quick as before. If it fails: `-DDBOY_PACKED_MORE=OFF`

The files (the last lines of `platform/packed_code.ld`: `Card.cpp`, `ff.c`, a preset's file, the samples made at start-up): next to none of it runs while the audio is held (12 B, `tools/pack_image.py`), so a slower one shows in the card's times and not in the sound. Against K11A: `wav_ms` for each `wav_kb`, `keep_ms_max`, `play_keep_pass_ms_max` and `check_ms_max` at most 10% above; `picture` and `samples` in `boot_at` at most 150 ms later; no song, kit or sample that fails to load or save. If it fails: delete those lines, and the code is in flash again

Free flash of the release build, 2026-12-23 after #1382: 46.8 KB with both packed, 21.5 KB with the panel back, 34.8 KB with the files back, 9.7 KB with both back. With `DBOY_BOARD_SESSION`: 27.0, 1.6, 15.0 KB, and both back does not fit. What lands after that takes from it
