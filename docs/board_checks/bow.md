# BOW, an engine (#1612) *staged* `DBOY_BOW`

**Waits for:** K15

**So far:** on card 14 0 late, and peaks under PIPE's (71, 69 and 63 against 74), but on average CELLO costs 3.6 points of a block more, REED 2.5 and FLUTE 0.8, all synth lanes together. That build had `DBOY_SMALL_SOUND`, which called BOW's small functions instead of putting them in line. So measure it again without that

**What it is:** a string kept sounding by a bow, a reed or a flute's jet (`engines/Bow.cpp`). Two delay lines in the lane's SDRAM, less than STRING has there: a new low note writes up to 1,000 places of them at once, so the block it starts in is its dearest

**Its set:** 24 presets, the kit ROSIN ROOM and the Starter FERRY REEL wait in `content/staged/bow` (`tools/staged_content.py`). A build with the option on has the Starter; the card needs `tools/make_sd_content.py DIR --bow` for the rest

**Check:** the run `new engine gov`, SYNTHS ON CELLO, REED and FLUTE beside SYNTHS ON PIPE. Then by hand, on one lane with a held note: PRESS and PLACE from end to end, HAND through all three, a line of notes with GLIDE at 0 and at 60, and the lowest key. Then FERRY REEL (PROJECTS, last of RINK) with FILL held: its dearest block is 48% by the model, 21% on average

Its pages too: HAND and BODY with a held note, PRESS and BRIGHT turned from end to end, and the picture time read (`gfx/scenes/NextDoor.cpp`; the card needs `make_sd_content.py --bow`)

**Pass:** a voice costs no more than STRING's PIPE does (3,320 instructions a block counted, PIPE 3,391), and no block comes late. Every note speaks at once, stays on its pitch as PRESS and PLACE turn, and nothing clicks between two notes. No picture takes over 33 ms (estimated: 13 on average, 31 at most, while BRIGHT turns)
