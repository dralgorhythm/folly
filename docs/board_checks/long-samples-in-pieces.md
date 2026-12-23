# Long samples in pieces (release review A8)

**Waits for:** #1206

**Check:** `NEMDIAG.TXT` on the card, a stereo WAV of 10 s or more in `/Sample/KICK`. Play a song with a sampler lane; turn that lane's SAMPLE knob to the long file and press PLAY/STOP and other keys while it loads; preview it as well

**Pass:** Every press works at once; the lane plays its old sample until the new one starts; `max_wait_us` in NEMDIAG under 20,000 (it was 449,000 in K6). Note how long the new sample takes to arrive
