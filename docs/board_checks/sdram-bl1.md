# #71 *staged* `DBOY_SDRAM_BL1`

**Waits for:** K15, #71

**So far:** BY EAR ONLY: the numbers of card 14 pass (full mix 33.9 / 72.4 against 33.9 / 72.6; everything at once 48.4 / 90.3 against 48.0 / 89.8; 0 late, no hang). It is no faster

**Check:** `burst=1 pipe=2` had `errors=0` on K9. A/B: full mix 2 min, save, load, STOP

**Pass:** B: sounds the same, no hang; `load_avg` and `load_max` no worse. Then the default changes: ST's own set-up for this memory family uses burst length 1
