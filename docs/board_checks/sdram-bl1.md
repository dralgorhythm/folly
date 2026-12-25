# #71 *staged* `DBOY_SDRAM_BL1`

**Waits for:** K15 (its log), #71

**So far:** the numbers of card 14 pass (full mix 33.9 / 72.4 against 33.9 / 72.6; everything at once 48.4 / 90.3 against 48.0 / 89.8; 0 late, no hang). It is no faster, so the default stays and the option goes out once card 15 is read

**Check:** `burst=1 pipe=2` had `errors=0` on K9. A/B: full mix 2 min, save, load, STOP

**Pass:** B: sounds the same, no hang; `load_avg` and `load_max` lower, or it isn't worth having. (ST's own set-up for this memory family uses burst length 1)
