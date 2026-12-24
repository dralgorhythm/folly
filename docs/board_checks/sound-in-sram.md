# PRISM, FM and COLOUR run from RAM_D2 and RAM_D3 (#1176) *staged* `DBOY_SOUND_IN_SRAM`

**Waits for:** K15, or the card after it

**What it is:** 42.7 KB of the sound's code (`platform/d2_code.ld`, `d3_code.ld`) packed in flash and copied to two small memories at start. The debug mailbox, which only a probe on the board's pins can read, is left out for it. 21.7 KB of flash back and 164 KB more for the samples (counted, every option on). Running a third of the sound from SDRAM failed on an earlier card (#1738): there a line of code takes about 130 cycles to come, from flash about 60, and from here about as long as from flash (estimated)

**Check:** two builds of one commit, with and without it, on the runs `songs`, `vending gov`, `mirror gov` and `full mix gov`. COLOUR is in every one, PRISM in three

**Pass:** no block comes late, and no crash at start. `load_avg` at most 0.5 points above the other build's in every part, `load_max` at most 2. Then it becomes the only build, and the mailbox an option that is off
