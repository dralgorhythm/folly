# BAD LINE on a lane (#1612) *staged* `DBOY_BAD_LINE`

**Waits for:** K15 (its log)

**So far:** the numbers of card 14 pass (0 late, the part 2.5 points of a block over NO SLOTS, 0.8 units; pictures 28 ms at most). A listener heard nothing wrong with it on card 14

**What it is:** a lane effect that loses pieces of the sound, or sticks on them, band by band (`fx/lane/BadLine.cpp`). It reads and writes 128 KB of SDRAM in a row and draws anew at each PIECE, so the block a piece starts in is its dearest

**Check:** the `slots` tour of a build with the option on, and its card made with `make_sd_content.py --bad-line` for its picture: the BAD LINE part beside RESONATOR and NO SLOTS. By hand, when somebody can (#1206), its FX page on screen, on a break: PIECE through all five while it plays, LUCK through all sixteen, STOP and play a lane by its key

**Pass:** on the page: its clouds and its snow turn smoothly with LOSS all the way up. A picture takes at most 33 ms (22 on average and 36 at most estimated); if it takes longer, slow the sway of the lamps' pools first. The part costs at most 1.4 units over NO SLOTS in its dearest second (1.19 estimated; RESONATOR 0.9), and no block comes late. No click when a piece goes or comes. The same four bars break the same way each time round
