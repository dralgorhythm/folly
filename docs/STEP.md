# STEPS and NOTES

Why a lane's steps and notes behave as they do. Keys and knobs: `docs/KEYMAP.md`, `docs/CONTROLS.md`, and in words `web/manual/manual.md`. The code:
`app/modes/StepHouse.cpp` (the hands), `app/modes/StepMode.cpp` (the knobs), `gfx/pages/House.cpp` (the picture).

## Two pages

One house, two questions: **STEPS** is when the lane plays, **NOTES** is which notes. Lane keys 1 to 8 are eight steps on STEPS, not ten, because a bar is two
halves of eight.

The knobs are the whole lane's until one step is taken in hand; then they are that step's, and stay so after the hand is off it. The page's key, a tap or an
arrow on STEPS gives them back to the lane. A step picked on one page is picked on the other, so its time and its note are one key apart.

On NOTES a key only plays, unless a hit is picked or REC is on. A keyboard that wrote whenever the song stood still lost notes nobody meant to touch.

SLIDE on NOTES has the seat of ARP GATE while there is no arpeggio, so no knob there is dead for long.

## While the song plays

- What a knob takes is **the note just heard**, not the step under the playhead: a hand lands about 200 ms after the ear asked for it (`kReachMs`). A key
  pressed just after the bar has turned is still meant for the bar that was there.
- The first thing a hand does to a step stops the page there, and the music plays on. A key that takes something away (clear, paste, the middle key) only
  stops the page the first time: the next press acts.
- A step's key is a tap or a hold. A tap switches the step as the key comes up; held for 350 ms, or used with a knob or another key, it switches nothing.
- A lane that a phrase or another lane plays has no steps to edit: the page says that PRINT keeps what it plays. A World over the lane leaves its steps there
  to edit, and the page says whether they are heard.
- A EUCLID lane leaves the written steps silent until PATTERN goes back to YOUR STEPS. Each hit plays the way the step it falls on is set, so its note, NUDGE
  or RATCHET can be turned and the rhythm goes on. A step switched on or off turns the hits as they stand into the lane's steps, that one changed. UNDO brings
  both back.

## Notes

**A step holds what was written, and PITCH reads it** (`app/Lens.h`). A step stores its pitch, in semitones over the lane's ROOT, and the chord it was written
over. The lane remembers its home: how far ROOT sat over the key note, and the scale, when its first note went in. `PITCH` is a lens over those notes, read as
each note starts. No lens writes a step, so `PITCH` turned back plays the lane as it was.

| PITCH | What a note plays |
|---|---|
| OWN NOTES | Its pitch, whatever the key and the chords are. |
| IN KEY | The nearest note of the scale now, where it stands. The lower on a tie. On a sampler lane: OWN NOTES. |
| TO CHORD | The nearest note the chord now sounds with, its seventh or ninth too. On a sampler lane: OWN NOTES. |
| FOLLOWS KEY | It moves with KEY. A scale of the same size keeps its degree (a major third becomes the minor's); a scale of another size takes the nearest note. |
| FOLLOWS CHORD | The same job in the chord now: that chord tone, as many scale steps above it, as many semitones above those. Under the chord it was written over, itself. |
| AUTO | By the kind of sound: a bass and chords follow the chords, a lead follows the key, a drum is IN KEY. |

**A kept note** is one no lens could give back as it was heard: outside the scale on IN KEY, or written while no chord is known. No lens moves it. On a lane
that follows it still moves with KEY.

**A step no hand wrote** (a rhythm's hit where nobody gave a note) has no chord in its marks and is not kept. On a lane that follows it plays the lane's
resting position and never asks the note byte. So a rhythm made, grown, cleared or loaded needs nothing to give its steps a note, and PRINT leaves such a hit
as it found it.

**The home stays while the lane holds a written note**, on or off: a note turned off keeps its place for the hand that turns it on again. A lane wiped of
every written step takes its home from its next note.

**Positions are what a hand counts in.** The NOTE knob, the note keys, a Starter's table, a World's hits and a Phrase count in semitones over ROOT, degrees of
the scale or tones of the chord, as the lens has it. They are turned into the stored form at the door and read back there (`app/Spelling.h`). The pages read a
note through the same functions the sequencer does, so the name on the step is the note that sounds.

**A Phrase's note is a position and the semitone beside it.** A Phrase has no lane, so no ROOT, home or chord to store a pitch against: each step holds the
position and whether the note was one semitone over or under it (`phraseNotch`, `phraseAbove` in `app/Model.h`). So a blue note moves with the key and a
leading note under a chord tone moves with the chord. Whatever makes, prints or plays a Phrase has to keep the semitone. It is kept only where it stays right
away from home:

- It is a single note's. A chord, and a chord lane's arpeggio, is the harmony at its position, and takes none.
- On a lane that counts chord tones only a note outside the lane's home scale has one. A note of the scale beside a chord tone (B over A minor) would leave
  the scale under the next chord, so it goes to the chord tone at or under it, as does any note further than a semitone from every tone.
- A MIDI melody keeps its semitones when it is in the song's key: three notes of four in the scale. A tune from another key is fitted to the scale whole,
  because the same folder serves every song. A file read as a bass, arp or chord part holds chord tones alone.
- A Phrase has no home scale, so with SCALE turned to five notes its sharps stay where a lane's own steps would be pulled inside.

**24 positions each way** of the lane's resting note is the NOTE knob's range. An octave that would leave it does not happen, and with several steps held none
of them moves: stopping at the limit would change the tune. For more, move the lane's ROOT. A lens turn can leave a note past that range. It plays; the NOTE
knob starts from the range's end.

**ROOT ONLY.** Where the lane's sound is a chord by itself, a chord step doesn't stack on it (`app/ChordSound.h`). An FM sound with CHORD on takes the step's
chord for that step, in one voice, so it stays in the song's key. A sample marked WHOLE in its folder's TAGS.TXT can't change its chord: it plays the root
alone, as does any lane of one voice (STRING, MODAL, METAL and DRUM always are). The MIDI channel still sends the whole chord, and an arpeggio still walks it.

**A step's own sample** works as every sample knob does (`docs/SAMPLE_BROWSER.md`). On a sliced lane, + and − with a step held go four slices on or back,
below the first to AUTO, the slice of the step's place (`docs/SLICES.md`).

## What it costs

What stands still is painted once (`tools/art/house.py`); lanterns, windows and lights are drawn over it. A bar that turns, and a room that opens, come in
over a few pictures, because no single one has time for all of it. `screen_budget_house_test` holds the tiles.
