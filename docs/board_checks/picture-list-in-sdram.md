# The picture's list in SDRAM, and the sequencer, the sampler and BAD LINE run from RAM_D1

**Waits for:** #2386: keep the files in RAM_D1, or take one out

**So far (2026-12-29):** nothing late, the pages within 4% of before, `unpacked` 498. The songs are not lighter: the same as on 1.0.1, or up to 0.6 points dearer on average

**Check:** the runs of K23 again: `songs`, the pages under a whole LEMON SODA, `start`.

**Pass:** `songs` no dearer than K23's, part by part (the model says 1.6 points less in a song's dearest block, on average). SCOPE, MIX and COLOUR within 5% of K23's 19.3, 19.6 and 23.6 ms, still
about 30 pictures a second. `late` 0. `unpacked` at most 500 (K23: 436; about 60 more are expected).

If the songs are dearer, take the file of the dearer part out of `platform/d1_code.ld`. If the pages are slower, give the list its place in RAM_D1 back (`main.cpp`), which needs all three files out.
