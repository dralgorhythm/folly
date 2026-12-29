# Slices

How to use them: the manual (The sampler). This page is why they behave as they do.

BEATS is guessed from the loop's length and the tempo when MODE comes on. At another tempo FIT on SLICES keeps the pitch and leaves gaps or cuts
slices short; on PITCH it speeds the loop up like a record. Turning SENS or GRID cuts the sample again and drops hand edits; UNDO brings them back
with the old cut.

## Playing

**STEP.** A step plays the slice of its place in the lane, or the one STEP SLICE gives it (on NOTES with a hit picked).

**SYNC.** The loop runs on the song's clock whatever the lane's rhythm. Each slice falls at its own place in the beats, so the feel stays at any
tempo, and swing bends the steps it falls in. The lane's steps are an overlay: a step's locks reach the slices it holds, STEP SLICE replaces them, and
PROB can drop them. SYNC slices play once, whatever PLAY says.

**MIDI.** On a sliced lane alone on its channel the keys play the slices from the lane's note up. A lane that shares its channel, as the drum lanes do
on 10 by default, has one note and plays its first slice.

**In SWITCHYARD** a SYNC loop goes where the trams go, a line at a time: with every tram at home it must be the loop off the trams, sample for sample.

A lane's slices cut each other, so a chopped loop is one voice. Notes of a chord start together and all sound.

A slice runs 6 ms past its end and fades there, and the next one crossfades over its attack, so at the loop's own tempo the slices add up to the loop.
When the song is slower and no next slice is there yet, it turns back at its end and fades over what it has just played, so the next hit's first
moment is never heard early.

## How it is kept

Slices belong to the sample, not the lane: `Project::slices` holds the cuts of 16 samples, 32 slices each. A cut is for a file of a given length. If
the file changes, the lane stays silent until the panel has cut it again.

`detectSlices` (`app/Slicer.cpp`) runs in the main loop only. After a kit or a song lands it hears a second of the sample a pass, so the panel
goes on; a press cuts at once. It listens under 200 Hz by itself too, so that a kick under a ringing hat gets its cut.
When a loop has more attacks than the table holds, the loudest stay.
