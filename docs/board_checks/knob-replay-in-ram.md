# A knob's turn, TEMP and dealing a Starter run from RAM_D1 (#1176)

**Waits for:** the card after K20

**Check:** in the card's own runs, a song that plays recorded knob turns and one of the five dearest Starters, beside the same runs on K20. The image unpacks 8 KB more than without this.

**Pass:** it starts, `unpacked` at most 450, 0 late blocks, no run's average more than 0.5 points up and no peak more than 2. If one is: take `KnobHand.cpp` out of `firmware/platform/d1_code.ld`, and `PACKED_BYTES` back to 999424.
