# STEP

A lane's steps, drawn as a house: a room for each lane, a window for each step of the bar, a lantern for each note. Its keys and knobs are in `docs/KEYMAP.md` and
`docs/CONTROLS.md`, and in words in `web/manual/manual.md`. This page is why it behaves as it does. The code: `app/modes/StepHouse.cpp` (the hands),
`app/modes/StepMode.cpp` (the knobs), `gfx/pages/House.cpp` (the picture).

## Two faces

STEP pressed again goes from one to the other. On **STEPS** the lane keys 1 to 8 are eight steps, and the arrows go eight on or back. On **NOTES** all ten lane keys are
notes, and the knobs are the step's chord and the lane's arpeggio, or on a sampler lane the step's own sample. Eight and not ten, because a bar is two halves of eight.

## While the song plays

The page goes with the music, and what a knob takes is **the note just heard**: a hand lands about 200 ms after the ear asked for it (`kReachMs`), so the step under
the playhead would be the wrong one. The same goes for a key pressed just after the bar has turned: it is still meant for the bar that was there.

The first thing a hand does to a step stops the page there, and the music plays on. SHIFT with STEP goes back to it. A key that takes something away (clear, paste, the
middle key) only stops the page the first time: the next press acts. So nothing is lost that no hand was on.

A step's key is a tap or a hold. A tap switches the step as the key comes up; held for 350 ms, or used with a knob or another key, it switches nothing.

A lane that a World, a phrase or another lane plays has no steps to edit. The page shows what was heard and says that PRINT keeps it.
On a EUCLID lane a step switched on or off turns that one hit of the rhythm over; the rest of the rhythm still follows its knobs.

## Notes

**Two octaves each way.** A step's note stays within 24 semitones of the lane's root, as the file stores it. An octave that would leave that does not happen, and with
several steps held none of them moves: stopping at the limit would change the tune. For more, move the lane's ROOT.

**The note shown is the one that plays.** With a scale set, a synth lane's note is named after the scale has moved it.

**ROOT ONLY.** Where the lane's sound is a chord by itself, a chord step doesn't stack on it (`app/ChordSound.h`). An FM sound with CHORD on takes the step's chord for
that step, in one voice, so it stays in the song's key. A sample marked WHOLE in its folder's TAGS.TXT can't change its chord: it plays the root alone, as does any lane
of one voice (STRING, MODAL, METAL and DRUM always are). The MIDI channel still sends the whole chord, an arpeggio still walks it, and a song saved before this rule
keeps every note.

**A step's own sample** works as every sample knob does (`docs/SAMPLE_BROWSER.md`). On a sliced lane, + and − with a step held go four slices on or back, below the first to
AUTO, which plays the slice of the step's place (`docs/SLICES.md`).

## What it costs

What stands still is painted once (`tools/art/house.py`); lanterns, windows and lights are drawn over it. A bar that turns, and a room that opens, come in over a
few pictures, because no single one has time for all of it. `screen_budget_house_test` holds the tiles, and card K15 measured 28.2 ms for the slowest picture while playing.

The tests that hold the rest: `test_house_hands.cpp` (a player's timing), `test_house_keys.cpp` (every key), `test_house_edits.cpp` (every edit) and `test_house.cpp` (every knob is seen).
