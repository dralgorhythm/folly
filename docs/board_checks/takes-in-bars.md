# REC in bars: a take of LINE IN begins on the beat it was played on

**Waits for:** #1206

**Check:** Folly's own output into LINE IN, DUCK off, one lane with a hit on each beat. Play, open REC, HEARS on LINE IN, BARS on 2, REC. When the take goes round, listen to it over the song; then keep it (three bars) and listen again

**Pass:** The take begins on its first hit, with nothing of the hit cut off, and goes round as one sound with the song: no flam. The same from the lane. It starts 120 samples late (`kInputLate`, `BoardServices.cpp`), measured with a cable in takes of LINE IN on 1.0, where the words came five bits late and buzzed: that `audio/LineIn.h` puts them right has not been heard on a board (NEMDIAG.TXT, `line_in`: `bits_late` the same on both sides, `before` the same each time REC opens or not, no buzz in a quiet take)
