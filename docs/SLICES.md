# Slices

A sampler lane can cut its sample into slices and play them one by one. SLICE is a face of EXCITE; OK (three bars) there opens SLICE EDIT. The manual has the knobs. This page is why it behaves as it does.

BEATS is guessed from the loop's length and the tempo when MODE comes on. At another tempo FIT keeps the pitch and lets slices leave gaps or get cut (SLICES), or speeds the loop up like a record (PITCH). Turning SENS or GRID cuts the sample again; UNDO brings hand edits back with the old cut. A run of edits is one undo.

## Playing

**STEP.** A step plays the slice of its place in the lane: step 3 plays slice 3. STEP SLICE, on NOTES with a hit picked, gives a step a slice of its own; so do + and − with the step held, four slices at a time. With PLAY on LOOP a slice loops inside itself (`docs/LOOPS.md`); SYNC slices play once.

**SYNC.** The loop runs on the song's clock whatever the lane's rhythm. Each slice falls at its own place in the beats, so the feel stays at any tempo, and swing bends the steps it falls in. The lane's steps are an overlay: a step's locks reach the slices it holds, STEP SLICE replaces them, and PROB can drop them. STOP and MUTE end it.

**MIDI.** On a sliced lane alone on its channel the keys play the slices from the lane's note up. A lane that shares its channel, as the drum lanes do on 10 by default, has one note and plays its first slice.

Aboard SWITCHYARD (WORLD) a SYNC loop goes where the trams go, a line at a time. It may start part-way into a slice, with a 2 ms fade, plays a turned tram backwards, and answers a held door in pieces of CUT. With every tram at home it is the loop off the trams, sample for sample.

A lane's slices cut each other, so a chopped loop is one voice. Notes of a chord start together and all sound.

A slice runs 6 ms past its end and fades there, and the next slice crossfades over its attack, so at the loop's own tempo the slices add up to the loop. With no next slice there yet (the song is slower than the loop) it turns back at its end and fades over what it has just played, so it never lets the next hit's first moment through.

## How it is kept

Slices belong to the sample, not the lane. A project holds the cuts of 16 samples, 32 slices each, in `Project::slices`. A cut is for a file of a given length: if the file changes the lane stays silent until the panel has cut it again.

`detectSlices` (`app/Slicer.cpp`) runs in the main loop, never in the audio interrupt. It follows how fast the wave moves in 5 ms hops and how loud the end under 200 Hz is (so a kick under a ringing hat gets its cut), picks the sudden rises of either over the last 30 ms, and moves each cut back to where the attack begins and then to a zero crossing.
When a loop has more attacks than the table holds the loudest stay. The wait before the first sound (34 dB under the loudest) is not a slice.
