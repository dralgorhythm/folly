# STEP as a house: a room for each lane, a window for each step *staged* `DBOY_HOUSE`

**Waits for:** K15, #1680 and #1690

**Check:** A build with the option and a card from `make_sd_content.py --house`, by hand, 5 min. STEP on the demo: play it, go through all ten lanes with + and −, turn each of the eight knobs on a step that has a note, stop, and go through a lane's four bars. Then a Starter whose lanes are 64 steps long, at its fastest tempo, for a minute.

Then the hands, 5 min, stopped and playing: write a bar with keys 1 to 8 and the arrows, roll two keys at once, hold a step and turn VELOCITY, hold one and press an arrow, + and −, then C, P and the small ring on it, and UNDO each. Hold a step and press FX, turn a knob, and press STEP. While it plays, press the small ring once, then nine dots and STEP.

**Pass:** The lanterns' light is on the beat, the playhead crosses the room with no jumps, and the next bar comes in from the left with no half-drawn frame. Names and numbers can be read at arm's length in a lit room and in a dark one, and the ten lanes' colours can be told apart. `frame_us_max` under 33 ms while it plays, `late_blocks=0`. A tap always switches the step it was on, also just after a bar turns; no step changes that no hand was on; the small ring alone never empties the lane.
