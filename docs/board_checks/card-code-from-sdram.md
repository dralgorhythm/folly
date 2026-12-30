# The card's driver runs from SDRAM, and the card's open files lie there

**Waits for:** K27 (#2499)

**Check:** the usual runs, then by the log: a song and a kit loaded while another plays, a take kept, a song saved, a song exported.

**Pass:** the card is found at each start and `late_blocks` is 0. `unpacked` 500 at most, about 430 on a card build. `sdram_free_kb` 4 and `late_allocs` 0. A song with CHORUS up costs within half a point of K25's `FULL MIX, PLAIN` (its memory lies in SDRAM too). `song_pass_ms_max`, `keep_...` and `card_check_ms` within a tenth of K26's. No page over 33 ms that was under it (the canvas object, 1.7 KB, lies in SDRAM too).
**Not so?** Revert the pull request that packed the card's driver: it stands by itself.
