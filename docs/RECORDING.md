# Recording

How to use it: the manual (Recording). This page is why it behaves as it does.

- THRESHOLD, unless it is on BY HAND, needs the input over it for several samples, so one tick of noise does not start it. The 50 ms before that moment stay in
  the take, or the attack would be cut off.
- **REC** on a finished take asks first: AUTO STOP may have ended the take while you were reaching for the key.
- PRINT keeps what was just played. MUTE does nothing on this page, so a slip of the finger does not change the song.

## In bars

In a take in bars, THRESHOLD and AUTO STOP have no say. Sound on the line input arrives three blocks after the bar line it was played on, so
the take begins and ends that much later.

SYNC plays a loop from where one of its length comes round (two bars: bar 1, 3, 5 since PLAY). A take that began on another bar is turned to begin
there when it is kept (`Recorder::fromTheTop`).

A take is plain, as on FREE, once STOP, REC or a moving tempo has ended it early (TAKE LOST ITS BARS), or when it is kept by walking off the page or
with every slice map in use.

**OK** (three bars) makes the lane a plain sampler on SYNC. Its steps, effects, sends and movers are cleared in every Ground, and a card on the table
lets go of it, so that it plays what went round. The first slice carries the SWING it was played with (`kSliceSwing`), or SWING would move it twice. A
take of LINE IN is the bare voice, and its lane gets the VOICE TUNE it was heard through. A take of FOLLY mutes the lanes that
sounded in it, or the song would play twice. One UNDO brings all of it back.

HEARS is also what LIVE plays: LINE IN or a lane, saved with the song (`Project::hears`). FOLLY is for one take and changes neither. A
take of a lane goes round in that lane's place, and mutes it when it is kept.

The scale in the bakery, on LIVE's page and REC's, tunes what HEARS hears, a muted LIVE lane too (`gfx/Tuner.h`; A is 440 Hz). A note's period is looked
for over 87 ms of the strip and then measured over as many periods as fit in it, which is what makes it good to a cent (the test `tuner`). A chord
repeats like one low note, so a note counts only when something sounds as low as its period says. The mains' hum is a steady note, so 50 and 60 Hz and
twice those are left out while they are soft.

## Keeping it

OK sets the lane's TRIM so that the take is as loud as it was heard, with LEVEL and MAIN where they stand (`asLoudAsHeard`; the test `take_bars` holds
it to 1 dB). A take of a lane is made before that lane's LEVEL and MAIN, so it goes round there, through them and the song's mix, and the kept one's TRIM allows for that
lane's LEVEL. There a lane may be far over full scale, so the strip and the take hold it 12 dB lower (`Strip::kLaneWhole`), and whatever plays or judges their
samples gives that back (`whole()`); the kept sample is raised again, by as much of the 12 dB as fits. Until it is kept or dropped Folly hears that lane, wherever HEARS is turned. When HEARS was turned
inside KEEP LAST's bars, each part gets the level it was heard at, and the take is of the last one (`levelParts`; the tests `strip`, `take_bars`). With the sample list full, or too little memory for the bars, REC does not start.

A take plays from memory as soon as it is kept, and its file, `Sample/REC/PAPER TAKE 1.wav` (the song's first word and a number), is written behind it and read back, some 4 KB a piece between other work
(`Card::takeSome`); the song that names it is kept after that. If it fails the take stays in memory only, named UNSAV01 and on, says why, and
is written before the next save, the next load, or at the first STOP after a card is put back (`Card::keepLateTakes`). A power-off before that loses
it. A song that is loaded leaves it where it is, and has that much less memory for its samples.

## Memory

Samples fill their memory from the bottom, and a recording goes in what is free above them. Until the take is kept or dropped nothing new loads, no
sample moves, and a Program Change that would load a song while stopped is refused (SONG NOT LOADED: A TAKE IS OPEN).

When a sample needs room, samples the project no longer uses are dropped first; then it is refused with SAMPLE MEMORY FULL. A take drops nothing.
Previews have buffers of their own, so browsing never fills it.
