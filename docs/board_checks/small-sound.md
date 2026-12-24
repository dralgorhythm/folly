# Flash space *staged* `DBOY_SMALL_SOUND`: most of the sound's code compiled for size, 46.9 KB back

**Waits for:** K15, #1176

**So far:** FAILED on card 14 as it is: 0 late, but average load up to 4.5 points higher (hands on SUNDAY RADIO; 3.6 in the song, 3.4 in VENDING MACHINE; limit 2.5), peaks up to 9.4 (limit 5), and more given up by the load control. Of VENDING MACHINE's extra 1.6 units GRAIN is 0.8 and the sampler 0.7; a step's dearest block costs 1.6% of a block more in the full mix. Next: those three compiled for speed again, everything else for size

**Check:** A/B of one commit, the option the only difference (K14B against K14C), both with `DBOY_BOARD_SESSION=ON`: the demo, the full mix, `all at once`, the densest Starters, `slots`, `views` and `moves`, and with them `every knob gov` and `hands gov`, as the worst cases rise most when knobs, a pedal and pads move at once.

**Pass:** `late_blocks=0` in every part, and no more rungs given up than on the other build. `load_avg` at most 2.5 points above the other build's, also with lane effects, and `load_max` at most 5 in songs and 10 with every knob (`tools/board_cost.py`: +0.4 to +1.0 for the average song, +3.4 for the worst dearest block; `tools/qemu_kernels.py`, `stress.*`: +2.3 to +9.6 of instructions alone). Nothing sounds different: ten songs under QEMU differ by one step of 24 bits at most, or not at all.

The model prices every instruction the same. Code for size has more calls and jumps, so a card may find it dearer: if `load_avg` rises by more, write into `docs/PERFORMANCE.md`, "Flash", what an instruction cost on each build. When the option goes on, `platform/small_sound/itcm_functions.ld` becomes the only list, and the Kernels rows and the engines' `cost()` are written anew.
