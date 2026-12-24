# Flash space *staged* `DBOY_PACKED_SOUND`: a third of the sound's code packed in flash and run from SDRAM, 46.6 KB back

**Waits for:** K13, #1176

**Check:** A/B of one commit, the option the only difference, both with `DBOY_BOARD_SESSION=ON`: the demo, the full mix, `all at once`, the densest Starters (VENDING MACHINE, MIRROR BALL, SUNDAY RADIO, TWO WEATHERS), a song on STRING, GRAIN and samples, the lane effects (`slots`), `views` with a knob turning over the full mix (its drawing empties the instruction cache and shares the SDRAM), and `moves`. By hand on the build with it: start from power off five times, then ten minutes of playing.

**Pass:** It starts each time. `late_blocks=0` in every part, and no more rungs given up than on the other build. `load_avg` at most 2.5 points above the other build's, 4 with lane effects, and `load_max` at most 6 (`tools/board_cost.py`: 0.5 to 1.1 for the average song, 2.8 with effects and 3.7 in the dearest song of those, 5.9 for the worst dearest block, the higher ones with `--cold`). `sound` in `boot_at` at most 80 ms later. Nothing sounds different: the code is the same, only where it runs from.

What `load_avg` rises by says where the board lies between the table and `--cold`: write it into `docs/PERFORMANCE.md`, "Flash", as it decides whether the rest of the sound's code may follow. Then the option goes on, and the FLASH floor is set anew.
