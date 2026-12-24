# How slow the pages get when sound takes 75% *test build* `DBOY_FILL_LOAD`

**Waits for:** #1206 (the part by hand; the frames a second are in the log)

**Check:** The timed session on a build with the option and on one without. Then by hand on the first: every knob page while the densest song plays, taps and holds on the pads and keys, MIDI clock and notes from OUT to IN of the same board for a minute

**Pass:** The log says `fill_load=75`; `load_*` is the sound alone, as on the other build. For each part, `frames` and `ms` give the frames a second: this is the number the plan for more voices needs, no pass mark (K10 without it: 13 on SONG KNOBS AND PEDAL, 30 on SONG KNOBS, 27 on PLATE SIZE). No key missed, no clock or note lost
