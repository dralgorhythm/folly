# The load control spends the block made ahead (#1164, #1427)

**Waits for:** K12, #1164

**Check:** The two heaviest Starters with the load control on (`vending`, `mirror`), then twelve lane effects by hand: AMP, ROOM and ROOM on four lanes of MIRROR BALL, two minutes of playing with FX open.

**Pass:** `late_blocks=0`; no more rungs than the card before gave up; `frame_us_max` under 33,000. By hand: FX seldom says RESTING, nothing clicks as an effect goes or comes back, and the screen stays smooth
