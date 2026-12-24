# A song that lands on its bar trades only what that bar reads

**Waits for:** K15, #1680

**Check:** The Starter runs, where each song comes in on the bar of the one before it. In each, read the `step` number of `seq_worst`, `late_blocks` and `block_gap_us_max`.

**Pass:** `step` under 125,000 cycles in every run (K13 and K14: 132,000 to 186,000; the model says 67,000 less) and `late_blocks=0`. By hand, when somebody can (#1206): queue a song while one plays, change a step the moment it lands, and queue its second Ground: every lane plays its whole length, and the change stays
