# ROOM's page while a preset glides and while it is uncovered (#1187)

**Waits for:** #1206

**Check:** By hand, 2 min, a song playing: FX on a lane with ROOM. Tap the ring with a line, PRESET from CLOSET to TILED HALL and back a few times, then EFFECT from EMPTY to ROOM. A picture that takes longer than about 24 ms ends there and the next goes on where it stopped (`board/Lcd.h` `pictureUs`), so the shores may move a strip at a time: look for a seam. The same on CHORUS while TONE turns, the longest such run by estimate (#1100)

**Pass:** The shores glide without a stop or a seam, no worse than MIX's REVERB page does, and `frame_us_max` is under 33,000. If they stick: the shores take turns, two pictures for each step
