# Flash space `DBOY_PACKED_MORE`: the panel, the card's files and a preset's file packed in flash, run from SDRAM

**Waits for:** K12, #1176

**Check:** It is ON, so K12's first build plays it. No card played it before it went in: K11's first build has an older form of the panel, and its verdict against K11A is the first answer. On K12: `moves` (songs loaded, saved, undone and presets scrolled while playing), `views` with a knob turning, the demo and the full mix. By hand, 5 minutes: fast keys and knobs, save, load, UNDO held and pressed often, a kit and a sample from the card

**Pass:** `overruns`, `late_blocks` and `block_gap_us_max` no worse than K11A's in the runs both have (by the model a hold is at most 10 us longer); `frame_us_max` at most 1,000 above; `picture` in `boot_at` at most 150 ms later than K11A's; keys as quick as before. If it fails: `-DDBOY_PACKED_MORE=OFF` puts all of it back in flash (the song file's code stays packed, as in K11's first build). On 2026-12-23 that release build had 21,318 B free and passed the start-up, stack and packing checks, and a `DBOY_BOARD_SESSION` build 1,469 B; what lands after that takes from it
