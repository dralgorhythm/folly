# STEPS and NOTES

A lane's steps, drawn as a house: a room for each lane, a window for each step of the bar, a lantern for each note. Its keys and knobs are in `docs/KEYMAP.md` and
`docs/CONTROLS.md`, and in words in `web/manual/manual.md`. This page is why it behaves as it does. The code: `app/modes/StepHouse.cpp` (the hands),
`app/modes/StepMode.cpp` (the knobs), `gfx/pages/House.cpp` (the picture).

## Two pages

They are one house and two questions. **STEPS** (the ring between two dots) is when the lane plays: lane keys 1 to 8 are eight steps while
its key is held, or once SHIFT and its key have turned them, and the arrows go eight on or back. Eight and not ten, because a bar is two halves of eight. **NOTES** (the tuning fork) is which notes: the lane keys are a keyboard in the
same two ways, and the arrows pick a hit. With nothing held or turned they are the ten lanes, as on every page: they play and pick.

The knobs are the whole lane's: on STEPS the pattern it plays and how it goes, on NOTES what its notes follow and its arpeggio (`app/modes/SourceMode.h`). Take one step in
hand and they are that step's, and stay so after the hand is off it: hold its key on STEPS, or pick it with an arrow on NOTES. The page's key, a tap or an arrow on STEPS
gives them back to the lane. A step picked on one page is picked on the other, so its time and its note are one key apart.

On NOTES a key only plays, unless it is asked to write: a hit is picked, and takes the note; or REC is on, which stopped writes one step after another, and playing
writes where the key fell. A keyboard that wrote whenever the song stood still lost notes nobody meant to touch.

**SLIDE** on NOTES is the whole lane's, and a picked hit has its own. It has the seat of ARP GATE while there is no arpeggio, so no knob there is dead for long.

With the lane keys turned, SHIFT held makes them lanes for a moment on STEPS (on NOTES it is a semitone up, so there it is + and −).

## While the song plays

The page goes with the music, and what a knob takes is **the note just heard**: a hand lands about 200 ms after the ear asked for it (`kReachMs`), so the step under
the playhead would be the wrong one. The same goes for a key pressed just after the bar has turned: it is still meant for the bar that was there.

The first thing a hand does to a step stops the page there, and the music plays on. The page's own key goes back to it. A key that takes something away (clear, paste, the
middle key) only stops the page the first time: the next press acts. So nothing is lost that no hand was on.

A step's key is a tap or a hold. A tap switches the step as the key comes up; held for 350 ms, or used with a knob or another key, it switches nothing.

A lane that a phrase or another lane plays has no steps to edit. The page shows what it plays and says that PRINT keeps it. A World over the lane leaves its steps
there to edit, and the page says whether they are heard.
A EUCLID lane deals its own hits and leaves the written steps alone, silent, until PATTERN goes back to YOUR STEPS. Each hit plays the way the step it falls on is
set, so its note, its NUDGE or its RATCHET can be turned there and the rhythm goes on. A step switched on or off is another matter: the hits as they stand become the
lane's steps, that one changed, and the message says so. UNDO brings the rhythm and the old steps back.

## Notes

**A step holds what was written, and PITCH reads it** (`app/Lens.h`, issue 1935). A step stores its pitch, in semitones over the lane's ROOT, and the chord it was
written over. The lane remembers its home: how far ROOT sat over the key note, and the scale, when its first note went in. `PITCH` on NOTES is a lens over
those notes, read as each note starts:

| PITCH | What a note plays |
|---|---|
| OWN NOTES | Its pitch, whatever the key and the chords are. |
| IN KEY | The nearest note of the scale now, where it stands. The lower on a tie. |
| TO CHORD | The nearest note the chord now sounds with, its seventh or ninth too. |
| FOLLOWS KEY | It moves with KEY. A scale of the same size keeps its degree (a major third becomes the minor's); a scale of another size takes the nearest note. |
| FOLLOWS CHORD | The same job in the chord now: that chord tone, as many scale steps above it, as many semitones above those. Under the chord it was written over, itself. |
| AUTO | By the kind of sound: a bass and chords follow the chords, a lead follows the key, a drum is IN KEY. |

No lens writes a step, so `PITCH` turned back plays the lane as it was. Before this a step held a position, and what a position meant was the lane's `PITCH`: a turn
of it read every note as something else, and a note outside the key could not be kept at all.

**A kept note.** A note no lens could give back as it was heard (one outside the scale on IN KEY, one written while no chord is known) is marked kept. No lens moves
it. On a lane that follows it still moves with KEY.

**A step no hand wrote** has no chord in its marks and is not kept: a rhythm's hit on a step nobody gave a note. On a lane that follows it plays the lane's resting
position, which is where a note written on position 0 plays (BASE's degree, or that tone of the chord now), and it never asks the note byte. So a rhythm made, grown,
cleared or loaded needs nothing to give its steps a note, and PRINT leaves such a hit as it found it.

**The home stays while the lane holds a written note**, on or off: a note turned off keeps its place for the hand that turns it on again. A lane wiped of every
written step takes its home from its next note.

**Positions are still what a hand counts in.** The NOTE knob, the note keys, a Starter's table, a World's hits and a Phrase count in positions: semitones over ROOT,
degrees of the scale, or tones of the chord, as the lens has it. They are turned into the stored form at the door and read back there (`app/Spelling.h`), and BASE is
the lens's, never a position's. The pages read a note through the same functions the sequencer does, so the name on the step is the note that sounds.

**A Phrase's note is a position and the semitone beside it.** A Phrase has no lane, so no ROOT, home or chord to store a pitch against: each step holds the
position and, where the note was one semitone over or under it, that (`phraseNotch`, `phraseAbove` in `app/Model.h`; a Starter's "3#" and "4b" are the same
form). The lane plays the position where it stands now and the semitone beside it, so a blue note moves with the key and a leading note under a chord tone moves
with the chord. A lane kept as a Phrase, a Phrase printed to steps, what PRINT heard of one (the hit ring carries the semitone) and a melody read from a MIDI
file all keep it. The semitone is kept only where it stays right away from home:

- It is a single note's. A chord, and a chord lane's arpeggio, is the harmony at its position, and takes none.
- On a lane that counts chord tones only a note outside the lane's home scale has one. A note of the scale beside a chord tone (B over A minor) would leave
  the scale under the next chord, so it goes to the chord tone at or under it, as does any note further than a semitone from every tone.
- A MIDI melody keeps its semitones when it is in the song's key: three notes of four in the scale. A tune from another key is fitted to the scale whole, as
  every file was, because the same folder serves every song. A file read as a bass, arp or chord part holds chord tones alone.
- A Phrase has no home scale, so with SCALE turned to five notes its sharps stay where a lane's own steps would be pulled inside.

**24 positions each way.** A step's position stays within 24 of the lane's resting note, the NOTE knob's range. An octave that would leave it does not happen, and with
several steps held none of them moves: stopping at the limit would change the tune. For more, move the lane's ROOT. (A lens turn can leave a note past that range. It
plays; the NOTE knob starts from the range's end.)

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
