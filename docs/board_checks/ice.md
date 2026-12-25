# ICE on a lane (#1612) *staged* `DBOY_ICE`

**Waits for:** K15 (its log)

**So far:** the numbers of card 14 pass (0 late, the part 2.4 points of a block over NO SLOTS, 0.7 units; pictures 28 ms at most). A listener heard nothing wrong with it on card 14

**What it is:** a lane effect in which the highs arrive first and the rest falls after them, as a crack does across a frozen lake (`fx/lane/Ice.cpp`): up to 88 all-passes in a row at a quarter of the sample rate, with the lows led round them

**Check:** the `slots` tour of a build with the option on, and its card made with `make_sd_content.py --ice` for its picture: the ICE part beside RESONATOR and NO SLOTS. By hand, when somebody can (#1206), its FX page on screen, on a drum lane with a kick: DISTANCE and BEND turned slowly from end to end while it plays, KEEP LOW all the way down and up

**Pass:** on the page: the crack leaves the ship with each hit and gets to our side. The part costs at most 0.95 units over NO SLOTS (0.74 estimated; 0.98 with DISTANCE all the way up), and no block comes late. The turns glide. The kick stays on the beat
