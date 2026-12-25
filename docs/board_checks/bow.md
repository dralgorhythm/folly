# BOW, an engine (#1612) *staged* `DBOY_BOW`

**Waits for:** #1612: its numbers pass, the option goes on in its own change

**So far:** on card 14 0 late, and peaks under PIPE's (71, 69 and 63 against 74), but on average CELLO costs 3.6 points of a block more, REED 2.5 and FLUTE 0.8, all synth lanes together. That build had `DBOY_SMALL_SOUND`, which called BOW's small functions instead of putting them in line. The model says that is not the cause: with the plain code CELLO is 2.4 points over PIPE too, all seven lanes together, because a held string is driven all the time and PIPE only for its first 40 ms. A listener heard nothing wrong with it. Card 15, without the small code: CELLO 33.4 on average, REED 32.1, FLUTE 31.0 against PIPE's 30.3, peaks 69.8, 67.0 and 62.5 against 73.4, 0 late. CELLO's 3.1 points are accepted

**What it is:** a string kept sounding by a bow, a reed or a flute's jet (`engines/Bow.cpp`). Two delay lines in the lane's SDRAM, less than STRING has there. A note from silence lays the string it starts on a block at a time, as it is read

**Its set:** 24 presets, the kit ROSIN ROOM and the Starter FERRY REEL wait in `content/staged/bow` (`tools/staged_content.py`). A build with the option on has the Starter; the card needs `tools/make_sd_content.py DIR --bow` for the rest

**Check:** the run `new engine gov`, SYNTHS ON CELLO, REED and FLUTE beside SYNTHS ON PIPE, and CELLO FROM SILENCE (K16), where every note starts on a still string (62% of a block at its dearest by the model; 122% before #1771). By hand, when somebody can (#1206), on one lane with a held note: PRESS and PLACE from end to end, HAND through all three, a line of notes with GLIDE at 0 and at 60, and the lowest key. Then FERRY REEL (PROJECTS, last of RINK) with FILL held: its dearest block is 48% by the model, 21% on average

Its pages too: HAND and BODY with a held note, PRESS and BRIGHT turned from end to end, and the picture time read (`gfx/scenes/NextDoor.cpp`; the card needs `make_sd_content.py --bow`)

**Pass:** all synth lanes on CELLO cost at most 3 points of a block more than on PIPE on average, and no more at their peak: a held bow note costs about a third of a point a lane more, which is accepted. No block comes late, CELLO FROM SILENCE's neither. Every note speaks at once, stays on its pitch as PRESS and PLACE turn, and nothing clicks between two notes. No picture takes over 33 ms (estimated: 13 on average, 31 at most, while BRIGHT turns)
