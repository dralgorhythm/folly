# SCOPE, the page beside MIX

**Waits for:** K17 (its picture times), then #1206 (by eye; holds nothing)

**So far:** seen on the host and in films at the board's pace. It redraws 121 tiles a picture on average and 193 at most in the screen budget, MIX beside it 185 at most

**What it is:** a lane's last two bars as land over the sea, and its wave held still in the water in front (`gfx/scenes/Scope.cpp`, `gfx/Trace.cpp`). It compares the sound with itself for up to 170 lags a picture, in the main loop and out of SDRAM, so its thinking is as open as its drawing

**Check:** double ring, then the right arrow, on a song that plays, for half a minute on a drum lane and half a minute on a lane of chords with DELAY and REVERB up. Then STOP.

**Pass:** `frame_us_max` and `lcd_present_us_max` stay under 33 ms, no block comes late, and MIX is as fast as it was. By eye: the water does not flicker on a held note, and the page is still a few seconds after STOP
