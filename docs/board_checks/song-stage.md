# A song that comes in while another plays (#1104, #1163) *staged* `DBOY_SONG_STAGE`

**Waits for:** the next timed card, #1104

**Check:** The board session's PRESETS SCROLLED and SONGS LOADED AND UNDONE runs, or by hand: `NEMDIAG.TXT` on the card, load the full mix, PLAY, load the demo and let it land, UNDO, and again ten times

**Pass:** `overruns=0` and `late_blocks=0` in both runs (K10 without it: 1 and 2 in the first, 2 and 13 in the second, `load_max` 110% and 115%). In the worst block of the second, the step's cycles well under K10's 187,115: about 110,000 if memory is the whole cost (estimated). Every song starts on its first beat, and UNDO brings the old one back as it was

**Memory:** its 26 KB still fit in RAM_D1 beside the note queue (#1193), with about 7 KB to spare, so turning it on means lowering that region's floor. If it and the queue both prove their worth on the card, that is the trade to make
