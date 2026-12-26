# Recording

SHIFT + REC (the large ring) opens the REC page; REC alone records the lane keys into steps. The page takes what comes in at the line input, or what Folly itself is playing, and turns it into a sample.

The knobs and their words are the manual's (Recording). BARS says how long a take is; the rest of this page is about BARS on FREE, or a stopped song. CAPTURE on AUTO, as it starts, waits for the sound, so a take begins with it. AUTO STOP ends the take after that long below the threshold and leaves the silence out.

**REC** starts, or arms when CAPTURE is AUTO. Pressing it again stops a take, or gives up waiting. On a finished take it asks first, and a second REC drops the take and starts over: AUTO STOP may have ended it while you were reaching for the key.

## In bars

With the song playing and BARS on 1, 2, 4 or 8, **REC** waits for the bar line and the take ends by itself on another. It begins where a loop of that length comes round (a two-bar take on bar 1, 3, 5 since PLAY), because that is where SLICE on SYNC will play it, so the page says how many bars it still waits. CAPTURE, THRESHOLD and AUTO STOP have no say. What was played on a line reaches the input a little later (three blocks, 2.2 ms, on the board), and the take begins and ends that much later.

A finished take goes round with the song until it is kept or dropped: in place of the song when HEARS is on FOLLY, over it when it is on LINE IN. STOP in the middle, or REC, ends a take where it is, and it is then a take like one on FREE. When the free memory cannot hold the bars at this tempo REC says so and does not start.

Three bars gives the lane to the take: a plain sampler on SYNC, BEATS set, and its steps, effects, sends and movers cleared in every Ground, so that it plays what went round. One UNDO brings the whole lane back. Its slices carry the swing it was played with (`SLICE_SWUNG`), so SWING does not move them twice.

Any take, in bars or not, gets the TRIM that brings it back as loud as it was heard, with LEVEL and MAIN where they stand (`RecordMode.cpp`, asLoudAsHeard; the test `take_bars` holds it to 1 dB).

## Keeping it

**OK** (three bars) keeps the take on the selected lane. A lane with a synth on it becomes a sampler; one UNDO brings the synth back. **The small ring** drops the take. Leaving the page keeps a finished take in SOUNDS, in the folder REC, and leaves the lane alone, so one is never lost by walking off.

The sample list holds 4,096 samples. When it is full REC says so and does not start: a take that could not be kept is never recorded. The dot (PRINT) and MUTE do nothing on this page, so a slip of the finger does not change the song.

AUTO needs the input over the threshold for several samples, so one tick of noise does not start it. The 50 ms before that moment stay in the take, so the attack is not cut off. Keep the threshold above the noise of the source: the meter shows where that is.

A take is mono, 16-bit, at 44.1 kHz. A take that hits full scale says so when it ends.

## Where it goes

A take is saved as `Sample/REC/RECnnnn.wav` and read back from the card to check it before it counts as saved. If that fails the message says why, and the take stays in memory only, named UNSAV01 and on, and nothing else takes its memory. It is written, and gets its REC name, as soon as the card can take it: before the next save, the next load, or the first STOP after a card is put back (`Card::keepLateTakes`). Until then a power-off loses it, and so does a load while there is still no card.

If the card's folder is written with other capitals, `Sample/Rec` say, the take goes into that folder. FAT does not tell them apart, and a project finds a sample whatever its capitals, so the take's key `REC/REC0001.wav` still finds the file after a restart.

## Memory

A take is recorded into the samples' own memory (`audio/MemoryPool.h`): samples fill it from the bottom, and a recording goes in what is free above them, so the room for a take is what the project
leaves. Until a take is kept or dropped the free memory is lent out: nothing new loads, and no sample moves. A Program Change that would load a song while stopped is refused with SONG NOT LOADED: A TAKE IS OPEN, also while the recorder still waits for a sound.

When the pool is full a sample is refused with SAMPLE MEMORY FULL. Samples the project no longer uses are dropped first when a sample needs the room. A take does not do that: kept takes hold their
memory until the project is loaded again, and so does what a take finds in the way. The audition buffers stay outside the pool, so browsing never fills it.
