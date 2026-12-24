# Flash space *staged* `DBOY_PACKED_PANEL`: the lamps and the rest of the panel's helpers packed in flash, run from SDRAM as the pages are (K11's build also has the clipboard, held-ready sounds, the knobs' table, Starters and prints in it)

**Waits for:** K14, #1176 (the part by hand; the numbers passed on 2026-12-24, in the log)

**Check:** A/B of one commit, the option the only difference (or one build with it on, against K10's log), both with `DBOY_BOARD_SESSION=ON`: demo, full mix, the views with a knob turning, songs loaded and presets scrolled while playing. By hand: 5 min of fast keys and knobs, save, load, UNDO, a MIDI export. K11 played the older, larger form against K11A: no cost to the sound, but `picture` 162 ms later, and both crashed before songs were loaded (#1554), so that part is still open. K12 has the option off.

**Pass:** It starts, `packed=2` in every block. `overruns`, `late_blocks` and `block_gap_us_max` (it grows by the longest time the panel holds the audio off) no worse in any scene, songs loaded while playing above all; `load_avg` and `load_max` within 1 point; `frame_us_max` at most 1,000 above. `picture` in `boot_at` at most 150 ms later than with `packed=1` (32 M instructions more in the emulator). Keys as quick as before. Then the default changes, and the FLASH floor goes back to 64 KB
