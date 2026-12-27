# SCOPE, the page beside MIX

**Waits for:** #1206 (by eye; holds nothing)

**So far:** its picture times pass (log of 2026-12-25: 28.1 ms at most, still or turning, and no block late). Seen on the host and in films at the board's pace. It redraws 124 tiles a picture on average and 164 at most in the screen budget, MIX beside it 185 at most. Since that log its wave has soft edges (`Canvas::line`), as PRISM's and COLOUR's lines have: about 1.5 ms a picture more by estimate

**What it is:** a lane's last two bars as land over the sea, and its wave held still in the water in front (`gfx/scenes/Scope.cpp`, `gfx/Trace.cpp`). It compares the sound with itself for up to 170 lags a picture, in the main loop and out of SDRAM, so its thinking is as open as its drawing

**Check:** the run `views`, whose part SCOPE opens it over ten lanes that play, left alone and then with LEVEL turning. By eye: double ring, then the right arrow, on a drum lane and on a lane of chords with DELAY and REVERB up, then STOP

**Pass:** `frame_us_max` and `lcd_present_us_max` stay under 33 ms, no block comes late, and MIX is as fast as it was. By eye: the wave glides and has no steps, the water does not flicker on a held note, and the page is still a few seconds after STOP
