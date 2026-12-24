# Flash space *staged* `DBOY_SMALL_SOUND`: most of the sound's code compiled for size, 49.4 KB back

**Waits for:** K14, #1176

**Check:** A/B of one commit, the option the only difference (K14B against K14C), both with `DBOY_BOARD_SESSION=ON`: the runs of [packed-sound.md](packed-sound.md), and with them `every knob gov` and `hands gov`, as the worst cases rise most when knobs, a pedal and pads move at once. It can run on one card with `DBOY_PACKED_SOUND`: neither needs the other, and a build with both says what 89 KB cost.

**Pass:** `late_blocks=0` in every part, and no more rungs given up than on the other build. `load_avg` at most 2.5 points above the other build's, also with lane effects, and `load_max` at most 5 in songs and 10 with every knob (`tools/board_cost.py`: +0.5 to +1.5 for the average song, +4.3 for the worst dearest block; `tools/qemu_kernels.py`, `stress.*`: +2.3 to +9.6 of instructions alone). Nothing sounds different: ten songs under QEMU differ by one step of 24 bits at most, or not at all.

The model prices every instruction the same. Code for size has more calls and jumps, so a card may find it dearer: if `load_avg` rises by more, write into `docs/PERFORMANCE.md`, "Flash", what an instruction cost on each build. When the option goes on, `platform/small_sound/itcm_functions.ld` becomes the only list, and the Kernels rows and the engines' `cost()` are written anew.
