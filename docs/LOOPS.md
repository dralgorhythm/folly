# Loops

A sample whose PLAY is LOOP plays from START to END and round again. LOOP, a face of EXCITE, says how the end joins the start: AUTO looks for better points than the knobs', XFADE melts the end into the start, UNIT makes it milliseconds (up to 2 s) or a share of the loop (up to 50%), and CURVE is the shape. A fade is never more than half the loop.
On a lane in SYNC, which plays slices, the page is dim. A slice with PLAY on LOOP loops inside itself, and % means a share of the slice.

## The fade and the lap

What fades in is the sound leading up to START, so a one-bar loop stays one bar. With START at the very beginning there is nothing before it, so the end goes back to a point the fade's length in, and the lap is shorter by that much. Move START in if the lap has to be exact.

## Curves

| Curve | Use it for |
|---|---|
| LINEAR | Two ends in step, such as a held note on matching points. On unrelated sound it dips by about 3 dB. |
| EQ POWER | Two ends with nothing in common, such as noise or a texture. On sound in step it swells by about 3 dB. |
| LOG | The new sound arrives early and the old leaves late, close to EQ POWER. |
| MATCH | Works out the gains from how alike AUTO measured the ends to be, so neither case moves the level. With AUTO off it is EQ POWER. |

## AUTO

The search runs when the knobs have stopped, for each lane on an AUTO loop. Until it lands the lane plays the knobs' points, and a sound already looping moves to the new points when it next starts. Turning AUTO sets CURVE to MATCH.

- **EQ AMP** looks for two rising zero crossings where the wave on both sides of the join is most alike. For anything with a pitch, with XFADE off.
- **EQ POWER** looks for two steady places where the sound is equally loud over the length of the fade, then lines them up. For sound without a pitch, with a fade of 50 ms or more.

A step that locks START or END plays the knobs' points, with no search. So does a START, END or fade that the song, a take or the MORPH pedal is moving: a search takes too long to follow a sweep, and the song would play another loop the second time round.

Measured on seven kinds of synthesized sound, over 22,000 loops, as sample steps at the join, against the knobs' own points:

- With XFADE off, EQ AMP takes 5 to 27 dB off the click, and is better 71 to 96% of the time. EQ POWER gains up to 13 dB on drums and bass, and about nothing on breath.
- With a fade of 50 ms, both searches gain about 1 dB or less.
- MATCH: the middle of the worst dip or swell is 1.5 dB, against 2.2 to 2.7 dB for the other curves.
- A loop in a decaying note still steps in level at each lap, whatever the setting.

## A loop in motion

With XFADE off a loop jumps from its end to its start. At rest that is the player's own choice. While START, END, a FINE or XFADE is moving, for a second after, and for as long as the song, a take, TEMP or the pedal holds one of them away from the player's value, a hit's join is at least 5 ms long (`Instrument::loopHit`). A hit keeps its points until it ends.

## How it is kept

Found points go with the sample in `Project::loops`: 32 entries, one for each sample, START, END, AUTO, SEARCH and fade in use. With all 32 in use a further lane stays on its knobs' points. Points are found again if the file's length changes.

`findLoopPoints` (`app/Looper.cpp`) runs in the main loop. The panel waits while it runs, the audio does not: an estimated 50 ms with the audio idle, several times that with it busy, not measured on the board.
