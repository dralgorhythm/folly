# The tracker

STEP's face for all ten lanes. It is the same steps as the step editor, written as text: a row is a step, a column is a lane, and all ten lanes are on screen. It is not a second sequencer. Nothing new is stored and the project format has not changed, so every project opens in it as it is, and what is written here is in the other two views.

It is STEP's second face (the right arrow). Every key and knob on it: `docs/KEYMAP.md`, `docs/CONTROLS.md`, and in words `web/manual/manual.md`. This page is why it behaves as it does.

## The screen

Sixteen rows, ten columns of 90 px. A cell shows the note and the velocity, `C-4 100`, and `C-4` is the note the step editor calls C4. A black key is `C#4`, or `Db4` in a key with flats. An empty step is dashes. On a sampler lane the note is a pitch, `+03`. Below octave 0, which only a low root reaches, the sign can't be the dash: `C_1`, `C#_1`.

The note is the one that plays: with a project scale set, a synth lane shows the note after the scale has moved it, and a high root that runs out of notes shows the top one. It is the same on the NOTE knob.

Two marks stand at the right of a cell: lime on top for locks, white under it for a chord, or on a sampler lane for a sample or slice of the step's own.

**Rows and lanes.** Lanes run in step with each other, on the pattern's step: the longest lane gives the rows, and a shorter one repeats (a lane of 5 plays its step 3 on rows 3, 8, 13 and so on), which is what the sequencer does. Repeats are dim. A repeat is the step itself: an edit there changes every repeat of it.

**Pages.** Over 16 rows there are two pages, fixed, and a strip under the grid shows which one this is and where the playhead is. The pages do not follow the playhead, and nothing scrolls: the display bus is slow, so only the playhead row moves. When the playhead is on the other page only a mark in the strip moves.

## The keys

- + and − walk the rows, and SHIFT with them turns the page. Lanes are picked by their keys, all ten, or with SHIFT and a side arrow; the side arrows alone are the page's faces.
- OK on an empty step puts the lane's last note there; on a note it opens the popover, and that note becomes the last note. OK held: side arrows move the note a semitone, + and − an octave.
- CLEAR (the small ring) removes the step, all of it: locks, chord, velocity. With a lock open it clears the locks and leaves the note.
- A lane key held for a moment and let go opens the lock of that lane's step on this row; held and turned, it edits that step.

OK acts when it comes up, because only then is it known to be a tap. Any other key or a knob while it is down means it was not one. The step editor still toggles the step on the press.

The last note is kept per lane, as an offset from the lane's root, because lanes have roots of their own: a note from the bass lane means nothing on the lead. A new lane starts on its root. It lasts until the power goes off; it is not in the project.

A step that is off in the Euclid rhythm and gets a note is switched on the way a tap does it, with `Step.ov`. A hit of the rhythm that CLEAR took off comes back the same way.

## The popover

It opens by itself beside the cell being edited, when OK or a knob touches the step, not when the cursor merely passes. It goes on the right while there is room and flips to the left near the edge, so it never covers the cell. It closes when you move on, change view or leave the screen, and OK closes it too.

Any knob on an empty step puts the last note on it first, so there is one rule, and undo takes it all back. The knobs of an empty step are dimmed. Three do not: the folder knob picks nothing, so it adds nothing; INVERSION has nothing to invert until the step has a chord; IN SCALE is not about the step.

On a synth lane the chord's notes come from `stepPitches()`, written to match the sequencer step for step and tested against it, so with a scale they are the notes after the scale.

Where the lane's sound is a chord by itself, a chord step doesn't stack on it (`app/ChordSound.h`). An FM sound with CHORD on takes the step's chord for that step, in one voice, so it stays in the song's key. A sample marked WHOLE in its folder's TAGS.TXT can't change its chord: it plays the step's root alone, as does any lane of one voice (STRING, MODAL, METAL and DRUM always are) and a step that locks CHORD itself, and the header says ROOT ONLY and why. The MIDI channel still sends the whole chord, an arpeggio still walks it, and a song saved before this rule keeps every note.

On a sampler lane the sample knob works as in the sample browser (docs/SAMPLE_BROWSER.md): the ring with a line held, it turns the folder and nothing is picked until the knob turns again, with the name in amber until then. A step with no sample of its own shows the lane's, unless the folder knob is elsewhere: then it shows, in amber, what the next turn takes. A chord on a sampler lane does play, so a step that has one says so, but it can't be set here.

## Limits

**±24.** A step's note stays within two octaves of the lane's root: the format and the NOTE knob hold it there. An octave move that would leave that does not happen at all: +15 stays +15, since stopping at +24 would change the note. A semitone stops at the limit. Either way the popover says STOPPED in red, and NOTE and OCTAVE turn red, until the next move that can be made. Octaves wider than that belong to the lane's ROOT.

**IN SCALE.** Offered once the project has a scale, off by default. On, NOTE and OK with left and right walk the notes of the scale, so every detent is a note you can hear change, also from a note the scale has moved; without it a detent can land on a note the scale snaps back. It is how you are working, not something about the song, so it is not saved. Sampler lanes have none: the project scale is for synth parts.

## Undo and locks

UNDO and SHIFT + UNDO (redo) work as elsewhere. Everything done to a step while its popover stays open is one undo, back to the step as it was, and CLEAR is one of its own.

A lock open on a step still works: it opens from a held key 1 to 10, or arrives from the step editor, and its cell has the dashed lime outline. The sound pages lock it as ever. Up and down leave it open; another lane closes it, as a lane does in the step editor.

## What it costs

Rows are 20 px on a 20 px grid because the display's tiles are 32 x 20: a row on the grid is one row of tiles, so the playhead costs two rows of them, about 60 of 810, and off the grid it would
cost three. That is why the heads share the 33 px above the grid. A page turn is the one big redraw (458 tiles). `testTrackerTiles` in `tests/app/test_app.cpp` measures them.

## Not in it

- No sound on entry: a note is heard when the pattern plays it. Nothing in `Services` plays one note on a part, and it wasn't part of the design.
- Arrow keys do not repeat when held.
- OK on a filled step does not copy its chord: the last note is a note.
