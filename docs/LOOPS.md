# Loops

The LOOP page says how a looped sample's end joins its start. A fade is never more than half the loop. On a lane in SYNC the page is dim. In STEP a
slice loops inside itself, and a fade in % is a share of the slice.

What fades in is the sound leading up to START, so a one-bar loop stays one bar. With START at the very beginning there is nothing before it: the end
goes back to a point the fade's length in, and the lap is shorter by that much. Move START in if the lap has to be exact.

## Curves

| Curve | Use it for |
|---|---|
| LINEAR | Two ends in step, such as a held note. Unrelated sound dips by about 3 dB. |
| EQ POWER | Two unrelated ends, such as noise. Sound in step swells by about 3 dB. |
| LOG | Close to EQ POWER: the new sound arrives early, the old leaves late. |
| MATCH | Either: the gains follow how alike AUTO found the ends. With AUTO off it is EQ POWER. |

## AUTO

- **EQ AMP** looks for two rising zero crossings where the wave on both sides of the join is most alike. For anything with a pitch, with XFADE off: it
  takes 5 to 27 dB off the click.
- **EQ POWER** looks for two steady places where the sound is equally loud over the length of the fade, then lines them up. For sound without a pitch,
  with a fade of 50 ms or more. There the fade does most of the work, and the search gains about 1 dB.

Turning AUTO sets CURVE to MATCH. A loop in a decaying note still steps in level at each lap, whatever the setting.

The search runs when the knobs have stopped. Until it lands the lane plays the knobs' points, and a sound already looping moves to the new ones when
it next starts. A step that locks START or END plays the knobs' points, with no search. So does a START, END or fade that the song, a take or the
MORPH pedal is moving: a search takes too long to follow a sweep, and the song would play another loop the second time round.

## A loop in motion

With XFADE off a loop jumps from its end to its start. At rest that is the player's choice, but while START, END, a FINE or XFADE is moving, for a
second after, and for as long as the song, a take, TEMP or the pedal holds one of them away from the player's value, a hit's join is at least 5 ms
long (`Instrument::loopHit`). A hit keeps its points until it ends.

## How it is kept

Found points go with the sample, in `Project::loops` (`LoopFit`). With all 32 entries in use a further lane stays on its knobs' points. Points are
found again if the file's length changes. `findLoopPoints` (`app/Looper.cpp`) runs in the main loop: the panel waits for it, the audio does not.
