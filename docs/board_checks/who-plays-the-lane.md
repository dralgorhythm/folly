# HOME and WORLD say who plays a lane (#1908)

**Waits for:** K18

**So far:** on the host the line over HOME's rows adds one tile to its dearest picture (103, mean 34.2), and WORLD's longer label one or two where something moves under it: traffic 93 (mean 52.0), switchyard 139, sandpile 115, owls while WAIT turns 110 (`screen_budget_test --print`)

**Check:** the run `views`, whose parts open HOME and each World while ten lanes play

**Pass:** `frame_us_max` and `lcd_present_us_max` stay under 33 ms on HOME and on every World, traffic above all, and no block comes late
