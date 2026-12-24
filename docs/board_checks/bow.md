# BOW, an engine (#1612) *staged* `DBOY_BOW`

**Waits for:** K15

**What it is:** a string kept sounding by a bow, a reed or a flute's jet (`engines/Bow.cpp`). Two delay lines in the lane's SDRAM, less than STRING has there: a new low note writes up to 1,000 places of them at once, so the block it starts in is its dearest

**Check:** the engine rows of a session on a build with the option on, BOW beside STRING. Then by hand, on one lane with a held note: PRESS and PLACE from end to end, HAND through all three, a line of notes with GLIDE at 0 and at 60, and the lowest key

Its pages too: HAND and BODY with a held note, PRESS and BRIGHT turned from end to end, and the picture time read (`gfx/scenes/Grasshopper.cpp`; the card needs `make_sd_content.py --bow`)

**Pass:** a voice costs no more than STRING's PIPE does (3,320 instructions a block counted, PIPE 3,391), and no block comes late. Every note speaks at once, stays on its pitch as PRESS and PLACE turn, and nothing clicks between two notes. No picture takes over 33 ms (estimated: 13 on average, 26 at most, while BRIGHT turns)
