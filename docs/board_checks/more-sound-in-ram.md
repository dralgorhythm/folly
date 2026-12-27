# DRUM, eight effects and the movers run from RAM_D1, the pages' notes lie in SDRAM (#1176)

**Waits for:** K21

**Check:** ten starts. In the card's own runs: the five dearest Starters, one of them with CRUSH, AMP and ICE on its lanes and TONE and SPRING in the mix, and the views (HOME, DRUM's and PRISM's pages, SCOPE), beside the same runs on K20, and KITE SEASON with its twelve effects (95.7 at its dearest on K20).

K21B is the same commit with the option OFF, and plays the songs, the effects and the Worlds again.

**Pass:** it starts, `unpacked` at most 500, 0 late blocks, no run's average more than 0.5 points up and no peak more than 2, no page's picture more than 0.3 ms longer. If a song is dearer: `-DDBOY_MORE_SOUND_IN_D1=OFF` puts the code back in flash (18 KB). `tools/board_cost.py` prices a line of code from RAM_D1 as a line of data from there (15 cycles, 60 from flash): this is its first test. If only pictures are: take back `.sdram_bss` (`firmware/platform/STM32H723ZGTX_FLASH.ld`) with the option OFF too, for RAM_D1 has not the room for both.
