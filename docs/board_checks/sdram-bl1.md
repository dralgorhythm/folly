# #71 *staged* `DBOY_SDRAM_BL1`

**Waits for:** #71, a build of its own on a card after K12

**Check:** `burst=1 pipe=2` had `errors=0` on K9. A/B: full mix 2 min, save, load, STOP

**Pass:** B: sounds the same, no hang; `load_avg` and `load_max` no worse. Then the default changes: ST's own set-up for this memory family uses burst length 1
