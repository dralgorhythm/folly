# A step stores its pitch (#1935)

**Waits for:** K19

**Check:** The safe-point build first, then the build with the cutover, never back: a build from before the cutover reads this build's songs with their following lanes on other notes, and if it saves one, the notes are lost for good (it writes the lanes without their home, and this build then takes the pitches for positions). The card's own run on the build with the cutover, over the song the safe-point build kept and the songs it left in `_HANDS`; then PROJECTS: open one of them, PLAY, and on SOURCE's `NOTES` page turn `PITCH` through its six stops and back

**Pass:** The log says `song=loaded` for each old song, `seq_worst` is no more than 5% over the safe point's on the same card, `overruns` 0. By ear (#1206, holds nothing): the song plays as the safe-point build played it, and it plays the same again once `PITCH` is back where it was. One known difference, which is no fail: a song with a chord of kind 5TH and a lane that follows the chords and meets one of its steps again under another chord (its loop shorter than the round) plays the octave on that step where the safe-point build played the fifth; the rehearsal heard it in 5 of 90 songs a random hand had been over, and in no Starter
