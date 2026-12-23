# #74 *staged* `DBOY_KEY_LEVEL`

**Waits for:** #1206, #74

**Check:** `NEMDIAG.TXT` on the card. Demo playing: two minutes of fast, messy playing on the lane keys and both pads, whole hands, rolls and holds; then STOP. Then hold nine dots and tap other keys

**Pass:** Every press sounds, no key sticks down or is missed. In a board session's block, `dropped=0` and `max_wait_us` no worse than before. The point is a missed edge: today such a key waits up to 50 ms, with this it is read at the next pass. K9 with it on: 454 key events, `dropped=0`, but `max_wait_us` 74,288 (the limit was 6,000); a song kept after a STOP held one pass for 69 ms in the same run, which may be all of it. Still to say: whether a press went missing or a key stuck
