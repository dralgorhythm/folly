# Flash space `DBOY_PACKED_MORE`: the panel, and the code for the card's files, packed in flash and run from SDRAM

**Waits for:** K12, #1176.

**Check:** All three parts are in K12's first build, and each has its own way back. No build has the option off: with it off a card build no longer fits. K11's first build has an older form of the panel, and against K11A it cost the sound nothing in the ten runs both played (the log), but `moves` crashed in both (#1554); no card has played the files' part or the words'. On K12: `moves` (songs loaded, saved, undone and presets scrolled while playing), `views` with a knob turning, the demo and the full mix. By hand, 5 minutes: fast keys and knobs, save, load, UNDO held and pressed often, a kit and a sample from the card

**Pass:** The panel (`Ui*.cpp`, what the option packs): `overruns`, `late_blocks` and `block_gap_us_max` no worse than K11A's in the runs both have, and in `moves` 0 late blocks and a gap no longer than K11C's 966 (by the model a hold is at most 10 us longer); `frame_us_max` at most 1,000 above; keys and knobs as quick as before. If it fails: `-DDBOY_PACKED_MORE=OFF`

The files (the last lines of `platform/packed_code.ld`: `Card.cpp`, `ff.c`, a preset's file, the samples made at start-up): next to none of it runs while the audio is held (12 B, `tools/pack_image.py`), so a slower one shows in the card's times and not in the sound. Against K11A: `wav_ms` for each `wav_kb`, `keep_ms_max`, `play_keep_pass_ms_max` and `check_ms_max` at most 10% above; `picture` and `samples` in `boot_at` at most 150 ms later; no song, kit or sample that fails to load or save. If it fails: delete those lines, and the code is in flash again

The words and the rare presses (`platform/packed_code.ld` from `Bindings.cpp` on: a knob's text, a kit put on a song, PASTE, a lane's new engine, and the start-up and main loop of `main.cpp`). At most 1,438 B of it runs in one stretch with the audio held (PASTE). On K12 the numbers above answer for it too; `sound` in `boot_at` is at most 50 ms later for this part, on top of what the others may take. By hand, 3 minutes while a song plays: every page's knobs, a kit from the card, a Ground copied and pasted, a lane's engine changed. If it fails: delete those lines, and the code is in flash again (12 KB)

All code outside the sound's path is also compiled smaller since K12 (`DBOY_TIGHT` in `firmware/CMakeLists.txt`): drawing a page takes 2% more instructions in the emulator. If `frame_us_max` or the keys are worse than K12's and the packing is not why, take the newer flags out of that list.

What each way back leaves free: the table in #1099.
