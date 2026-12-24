# Flash space *staged* `DBOY_PACKED_SOUND`: a third of the sound's code packed in flash and run from SDRAM, 46.6 KB back

**Waits for:** #1176 (timed 2026-12-24 and failed, in the log: kept in reserve until card K14 has settled that the sound's code compiled for size stays)

**Check:** A/B of one commit, the option the only difference, both with `DBOY_BOARD_SESSION=ON`: the demo, the full mix, `all at once`, the densest Starters (VENDING MACHINE, MIRROR BALL, SUNDAY RADIO, TWO WEATHERS), a song on STRING, GRAIN and samples, the lane effects (`slots`), `views` with a knob turning over the full mix (its drawing empties the instruction cache and shares the SDRAM), and `moves`. By hand on the build with it: start from power off five times, then ten minutes of playing.

**Pass:** It starts each time. `late_blocks=0` in every part, and no more rungs given up than on the other build. `load_avg` at most 2.5 points above the other build's, 4 with lane effects, and `load_max` at most 6 (set from an estimate without the card's kits; with them `tools/board_cost.py` says 1.2 to 3.8 for the average song, up to 4.8 with effects, 12 for the worst dearest block, the higher ones with `--cold`, so it may well fail: then the sound's code compiled for size is the way). `sound` in `boot_at` at most 80 ms later. Nothing sounds different: the code is the same, only where it runs from.

What `load_avg` rises by says where the board lies between the table and `--cold`: write it into `docs/PERFORMANCE.md`, "Flash", as it decides whether the rest of the sound's code may follow. Then the option goes on, and the FLASH floor is set anew.
