# The tracker

STEP's second face (the right arrow): the steps written as text, a row a step and a column a lane, all ten lanes at once. It is not a second sequencer.
Nothing new is stored, and what is written here is on STEP's other faces. Its keys and knobs: `docs/KEYMAP.md`, `docs/CONTROLS.md`, and in words
`web/manual/manual.md`. This page is why it behaves as it does.

## The screen

Sixteen rows, ten columns of 90 px. A cell shows the note and the velocity, `C-4 100`. A black key is `C#4`, or `Db4` in a key with flats; an empty step is
dashes; a sampler lane shows a pitch, `+03`. Below octave 0, which only a low root reaches, the sign can't be the dash: `C_1`.

The note is the one that plays: with a scale set, a synth lane shows it after the scale has moved it. The NOTE knob does the same.

Two marks stand at the right of a cell: lime on top for locks, white under it for a chord, or on a sampler lane for a sample or slice of the step's own.

**Rows and lanes.** The longest lane gives the rows, and a shorter one repeats, dim, as the sequencer does: a lane of 5 plays its step 3 on rows 3, 8 and 13.
A repeat is the step itself: an edit there changes every repeat of it.

**Pages.** There is a fixed page for every 16 rows, up to four, and a strip under the grid shows which one this is and where the playhead is. Nothing scrolls or follows
the playhead: the display bus is slow, so only the playhead row moves.

## The keys

- + and − walk the rows, and SHIFT with them turns the page. The lane keys pick lanes, and so does SHIFT with a side arrow.
- OK (three bars) on an empty step puts the lane's last note there; on a note it opens the popover, and that note becomes the last note. OK held: the side
  arrows move the note a semitone, + and − an octave. So OK acts when it comes up: only then is it known to be a tap.
- The small ring removes the whole step: locks, chord, velocity. With a lock open it clears the locks and leaves the note.
- A lane key held for a moment and let go opens the lock of that lane's step on this row; held with a knob turned, it edits that step.

The last note is kept for each lane, as an offset from the lane's root: a note from the bass means nothing on the lead. A new lane starts on its root. It lasts until the power goes off.

A step that is off in a EUCLID rhythm is switched on by a note the way a tap does it, with `Step.ov`; a hit that was cleared comes back the same way.

## The popover

It opens beside the cell when OK or a knob touches the step, not when the cursor passes, and flips to the left near the edge, so it never covers the cell. It
closes when you move on, change the face, leave the page or press OK.

Any knob on an empty step puts the last note on it first, and UNDO takes it all back. So the knobs of an empty step are dim. Three do nothing to it: the
sample knob while KNOBS is held picks nothing, INVERSION has nothing to invert without a chord, and IN SCALE is not about the step.

A synth lane's chord comes from `stepPitches()`, tested against the sequencer, so with a scale it shows the notes after the scale.

Where the lane's sound is a chord by itself, a chord step doesn't stack on it (`app/ChordSound.h`). An FM sound with CHORD on takes the step's chord for that
step, in one voice, so it stays in the song's key. A sample marked WHOLE in its folder's TAGS.TXT can't change its chord: it plays the step's root alone, as does
any lane of one voice (STRING, MODAL, METAL and DRUM always are) and a step that locks CHORD itself, and the header says ROOT ONLY and why. The MIDI channel still
sends the whole chord, an arpeggio still walks it, and a song saved before this rule keeps every note.

STEP SAMPLE works as every sample knob does (`docs/SAMPLE_BROWSER.md`). A step with no sample of its own shows the lane's or, in amber, what the next turn
takes. A chord on a sampler lane does play, so a step that has one says so, but it can't be set here.

## Limits

**±24.** A step's note stays within two octaves of the lane's root, as the format and the NOTE knob have it. An octave move that would leave that does not
happen at all, since stopping at +24 would change the note; a semitone stops at the limit. The popover says STOPPED in red until the next move that can be
made. Wider than that is the lane's ROOT.

**IN SCALE.** Offered once the song has a scale, off by default, not saved. On, NOTE and OK with the side arrows walk the notes of the scale, so every click is a
change you can hear; without it a click can land on a note the scale snaps back. Sampler lanes have none: the scale is for synth parts.

## Undo and locks

Everything done to a step while its popover stays open is one UNDO, and clearing is one of its own.

A lock opened here or on STEPS works here: its cell has the dashed lime outline, and the sound pages lock it as ever. + and − leave it open; another lane closes it.

## What it costs

Rows are 20 px because the display's tiles are 32 x 20: the playhead costs two rows of tiles, about 60 of 810, and off that grid it would cost three. A page
turn is the one big redraw (458 tiles). `testTrackerTiles` in `tests/app/test_app.cpp` measures them.

## Not in it

- No sound on entry: a note is heard when the Ground plays it.
- Arrow keys do not repeat when held.
- OK on a filled step does not copy its chord: the last note is a note.
