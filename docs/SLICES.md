# Slices

A sampler lane can cut its sample into slices and play them one by one. SLICE is a face of EXCITE; OK (three bars) there opens SLICE EDIT, one slice at a time, and OK again closes it. The words for players are the manual's.

## The SLICE page

MODE is OFF (the sample as ever), STEP (a step that fires plays a slice) or SYNC (the loop plays by itself at the tempo). BEATS, how long the loop is, is guessed from its length and the tempo when
MODE comes on. At another tempo FIT keeps the pitch and lets slices leave gaps or get cut (SLICES), or speeds the loop up like a record (PITCH). SENS is how small an attack counts as a new slice; GRID
cuts into equal parts instead.

Turning SENS or GRID cuts the sample again, a moment after the knob stops. UNDO takes that back, and hand edits come back with it.

## Playing

**STEP.** A step plays the slice of its place in the lane: step 3 plays slice 3, so the rhythm picks where the loop is chopped. STEP SLICE, on NOTES with a hit picked, gives a step a slice of its own; so do + and − with the step held, four slices at a time. A step can lock RANDOM and RND REV too, and every other sampler knob: pitch, filter, level, reverse.

**SYNC.** The loop runs on the song's clock whatever the lane's rhythm. Each slice falls at its own place in the beats, so the feel stays at any tempo, and swing bends the steps it falls in. The lane's steps still work as an overlay: a step's locks reach the slices it holds, STEP SLICE replaces them, and PROB can drop them. STOP and MUTE end it.

**MIDI.** On a sliced lane alone on its channel the keys play the slices from the lane's note up. Lanes sharing a channel, as the drum lanes do on 10 by default, have one note each, so that lane plays its first slice: give it a channel of its own.

Aboard SWITCHYARD (WORLD) a SYNC loop goes where the trams go, a line at a time. It may start part-way into a slice, with a 2 ms fade, plays a turned tram backwards, and answers a held door in pieces of CUT. With every tram at home it is the loop off the trams, sample for sample.

With PLAY on LOOP a STEP slice loops inside itself, with the LOOP page's fade (docs/LOOPS.md); SYNC slices play once.

A lane's slices cut each other, so a chopped loop is one voice. Notes of a chord start together and all sound.

## SLICE EDIT

START moves a slice between its neighbours. SPLIT halves one at a zero crossing; MERGE joins it to the one before.

A run of edits is one undo.

## How it is kept

Slices belong to the sample, not the lane: every lane on that sample plays the same ones. A project holds the cuts of 16 samples, 32 slices each, in `Project::slices`. A cut is for a file of a given length. If the file changes the lane stays silent until the panel, which watches for this, has cut it again. A sample missing from the card loses its cut.

`detectSlices` (`app/Slicer.cpp`) runs in the main loop on what is in memory, never in the audio interrupt. It follows how fast the wave moves in 5 ms hops and, beside that, how loud the end under 200 Hz is (so a kick under a ringing hat gets its cut), picks the sudden rises of either over the last 30 ms, and moves each cut back to where the attack begins and then to a zero crossing. When a loop has more attacks than the table holds the loudest stay. The wait before a recording's first sound (34 dB under its loudest) is not a slice: slice 1 is that first sound.

A slice runs 6 ms past its end and fades there, and the next slice of the lane crossfades over its attack, so at the loop's own tempo the slices add up to the loop with no hole between them. With no next slice there yet (the song is slower than the loop) it turns back at its end and fades over what it has just played, so it never lets the next hit's first moment through.
