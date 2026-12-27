# Recording

SHIFT + REC opens the REC page, which turns the line input, or what Folly plays, into a sample. How to use it: the manual (Recording). This page is why it behaves as it does.

- CAPTURE on AUTO needs the input over the threshold for several samples, so one tick of noise does not start it. The 50 ms before that moment stay in the take, so the attack is not cut off.
- **REC** on a finished take asks first: AUTO STOP may have ended the take while you were reaching for the key.
- PRINT and MUTE do nothing on this page, so a slip of the finger does not change the song.
- A take is mono, 16-bit, at 44.1 kHz.

## In bars

With the song playing and BARS on 1, 2, 4 or 8, a take begins and ends on bar lines, and CAPTURE, THRESHOLD and AUTO STOP have no say. SLICE on SYNC plays a loop from where one of its length comes round (two bars: bar 1, 3, 5 since PLAY), so a take that began on another bar is turned to begin there when it is kept (`Recorder::fromTheTop`).
What was played on a line reaches the input three blocks later (2.2 ms on the board), and the take begins and ends that much later.

A finished take goes round with the song until it is kept or dropped: in place of the song when HEARS is on FOLLY, over it when it is on LINE IN. STOP in the middle, REC, or a tempo that moves ends a take where it is (TAKE LOST ITS BARS), and it is then a take like one on FREE. When the free memory cannot hold the bars at this tempo it does not start.

**OK** (three bars) gives the lane to the take: a plain sampler on SYNC, BEATS set, and its steps, effects, sends and movers cleared in every Ground, so that it plays what went round. A card on the table lets go of that lane (`CardTable::leaveLane`): the take has the card in it.
A take of FOLLY mutes the lanes that sounded in it, or the song would play twice; while a solo is on, the lane takes their place in it. The first slice carries the SWING it was played with (`kSliceSwing`), so SWING does not move it twice. One UNDO brings all of the song back.

Walking off the page, or keeping it with every slice map in use, makes such a take a plain sample.

## Keeping it

OK keeps any take on the selected lane, with the TRIM that brings it back as loud as it was heard, LEVEL and MAIN where they stand (`RecordMode.cpp`, asLoudAsHeard; the test `take_bars` holds it to 1 dB). The small ring drops it. Leaving the page keeps it in SOUNDS, in the folder REC. With the sample list full REC does not start: a take that could not be kept is never recorded.

## Where it goes

A take is saved as `Sample/REC/RECnnnn.wav` and read back before it counts as saved. If that fails it stays in memory only, named UNSAV01 and on, and is written before the next save, the next load, or the first STOP after a card is put back (`Card::keepLateTakes`). Until then a power-off loses it, and so does a load with no card.

## Memory

Samples fill their memory from the bottom, and a recording goes in what is free above them. Until a take is kept or dropped that memory is lent out: nothing new loads, no sample moves, and a Program Change that would load a song while stopped is refused (SONG NOT LOADED: A TAKE IS OPEN).

When a sample needs room, samples the project no longer uses are dropped first; then it is refused with SAMPLE MEMORY FULL. A take drops nothing: kept takes hold their memory until the project is loaded again. The audition buffers stay outside the pool, so browsing never fills it.
