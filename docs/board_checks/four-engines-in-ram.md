# MODAL, STRING, METAL and GRAIN run from RAM_D1 (#1176)

**Waits for:** #1176 (the next card cut from main)

**Check:** PRISM, FM and COLOUR passed the same way in the two small memories beside it. Compare the songs and `new engine` runs with those of the card before it, by their names.

**Pass:** it starts, 0 late blocks, no run's average more than 0.5 points up and no peak more than 2. If one is: take that engine's line out of `firmware/platform/d1_code.ld`, for about 2.8 KB of flash each.
