# The design rules the code cites

A comment that says `design L12` or `design 14.3` means a row here. The numbers come from the design record the instrument was built
from, which is not in the repo; this page keeps what each number means. The code and its tests decide what is true today: where they
differ from a row, fix the row. `tools/doc_refs.py` fails on a citation that has no row, and on a path to a file that isn't here.

## Rules (L)

| Rule | What it says |
|---|---|
| L1 | A lane head holds the lane's pattern (steps, Euclid, a world, FOLLOW another lane, a phrase), its channel, how world and steps combine, its length and its answer to Energy (`LaneHead` in `app/Model.h`) |
| L2 | A step holds on, note, velocity, gate, chance, timing offset, ratchets, a four-level Energy window and one condition (`StepCore`) |
| L3 | Sounds, effects and mix belong to the project. Steps, lane heads, worlds, seeds and knobs belong to a Ground. Tempo and swing follow the project unless the Ground has its own |
| L4 | A world's hit is tick, channel, velocity, one value 0 to 127 and a rank; rank 0 is the most essential |
| L5 | WORLD's knobs: the world's own four on top; CYCLE, MISCHIEF, QUANTIZE and the lane's CHANNEL below. The host does the lower row |
| L6 | A world publishes three readings, 0 to 65535 read as 0 to 1, never floats. World zero (the transport) gives bar position, beat pulse and Energy |
| L7 | EXCITE and BODY belong to the engine. COLOUR is one shared stage (filter, drive, level, pan, sends) that runs once a lane, after its voices are summed, and each part of it costs nothing when neutral |
| L8 | A sound has four movers (`app/Mover.h`). Each has a source (one of seven waves, a world's reading, world zero's, a hit's velocity or value, MIDI's wheel or pressure, another lane's hits), a target (one of the engine's own points, the lane's PITCH, FILTER, LEVEL, PAN, LOW, MID, HIGH, COMP, PUMP or a send, or a value of one of its three effects) and a DEPTH; readings are followed smoothly, per hit or per bar. MOD is their page |
| L9 | The ten lane keys are the ten lanes on every page: a key plays its lane and selects it, SHIFT + key selects silently, and on MIX and the whole mix's pages both are silent. A held key lends them its own things (STEPS, NOTES, HARMONY, HOME's Grounds, the hand, a World); SHIFT with STEPS, NOTES, HARMONY or WORLD keeps them so, until L, the same again or a page they don't fit. Velocity is fixed, with accent while FILL is held. While REC is held or latched, what you play is written |
| L10 | The panel map: what each key opens. `app/KeyMap.h` is the truth, `docs/KEYMAP.md` prints it |
| L11 | What the redesign cut: parts and the PART key, patterns 1 to 16, the GLOBAL page, the mixer's four views |
| L12 | TEMP takes knob turns on sound, world, mix and effects; never tempo, model or source changes, never key presses. Letting go sends everything home on one landing: PUNCH (a hard cut, the default) or GLIDE |
| L13 | FILL on a plain step lane follows the lane's Energy response: an accent and a ratchet on its last hit of the bar, except a kick, which only accents. A Ground that rests at Peak keeps the accent, on every step and phrase hit, without the roll |
| L14 | PRINT turns what a lane just played into its steps: the window is the Ground's length, the steps are replaced, and it is one UNDO |
| L15 | The table has one When, one What and one Where place. A new card covers the one there; lifting it brings that back, one level deep. A Starter is not a table card: it makes the Ground. Cards land and lift on the line LANDS says, the bar unless the player turned it |
| L16 | What a card can do is a fixed set of effects (`CardDo` in `app/Cards.h`), each aimed by role ("busiest lane"), never by lane number. An offset may ramp in over bars; lifting is always a plain jump |
| L17 | Power-on resumes the last song, or loads the demo. Work is kept on STOP. A save holds the table and the hand, never a held TEMP |
| L18 | Lane lights: lit is selected, a blink is a hit; while a key is held they answer only that key. Left bar: level. Right bar: the bar clock, brighter with Energy |
| L19 | A world's drawing is a static frame and at most about 16 small moving marks, redrawn only where they moved |
| L20 | UNDO has its own key and takes back up to `cap::kUndoGestures` presses and turns (`app/Undo.h`) |
| L21 | Energy has a resting level, stored a Ground. FILL raises it, SHIFT + FILL lowers it to the floor by the bar line, and cards may offset it |
| L22 | DRIFT, a COLOUR knob, moves each hit's level, pitch and tone a little. At 0 every hit is identical. Pitch rides on the note event, so a ringing tail keeps its own |
| L23 | COLOUR's filter is one knob: left closes a low pass, right opens a high pass, centre is off. A two-layer drum has layer A on the top row and B below |
| L24 | Swing stretches the whole step, and ratchets, arpeggios, slices and gates inside it stretch with it |
| L25 | Chance is dealt from the Ground's seed, so a song plays the same from every PLAY; a reseed is the way to new dice |
| L26 | A card may have a LIFE in bars; when it ends the card lifts itself on the bar line, as a hand would |
| L27 | Two hands. The left corner key (KNOBS, a ring with a line) is for the knobs and the right one (SHIFT, nine dots) for the keys, and neither does the other's job. KNOBS shows the knobs that lie behind the page's own, on every page that has any: held, while it is held; tapped, until it is tapped again or another page is opened; a page with none says so. A key that comes up with nothing used was a tap; one that was used while down was a hold. A page held and used is borrowed, and springs back. One slow click is one step on every knob, and a quick turn crosses it (`app/KeyFeel.h`, ctest two_hands, knob_feel) |
| L28 | SHIFT + a key is that key's job for everybody, the same on every page: HOME the song, SOUNDS a kit, STEPS and NOTES the lane keys, MUTE the break, PLAY the whole song, three bars a save (`app/UiBand.cpp`). A key with nothing for everybody does what it does alone |

## Choices of feel (T)

Decided by ear or eye, so a change to one is a question for the owner, not a refactor.

| Choice | What was picked |
|---|---|
| T5 | PRINT replaces the lane's steps; it doesn't merge |
| T7, T8 | Most Dares act, a few only speak. A card has a playful line over a dry line that says what it does |
| T9 | The names: Starters, Dares, Moves; the worlds' names; EXCITE, BODY, COLOUR |
| T12a | COLOUR has the same eight knobs on every lane |
| T14 | The right light bar is a bar clock, not a second meter |
| T17 | The arrows go round the pages of one key and never leave it (STEPS: along the steps; NOTES: along the hits); the page's key again goes back. A key alone is the lane's, SHIFT with COLOUR, FX or MIX is the same place for the whole mix, in gold |
| T23 | PUNCH: one knob over the whole mix |
| T24 | THROW: hold FX and press a lane key, and the lane spills into the echo |
| T25a | CHORUS is a choice for a send slot, not a third send |
| T28 | Changing an effect's model dips for a few ms and drops the old tail: it is setup, not performance |
| T32 | Where a Ground says so, play a turnaround chord |
| T33 | The demo set's chords, around A minor with one borrowed major |
| T34 | The I key is HARMONY; the settings are nine dots + the MIDI key (top right F) |
| T38 | Phrases come from plain `.mid` files in a folder on the card |
| T43 | Browsing may read the card while playing; nothing that lands on a bar line may |
| T44, T45 | Our own factory samples are CC0; the first pack stays under 6 MB on the card |
| T48 | How-to lives in a key map made from the code; messages on the screen only say what happened |
| T51 | A player's own library comes in through a script over a folder, and is heard on the device |
| T55 | Each engine has at least 32 presets, and none makes more than 40% of the library |
| T58 | Five later cards: Stutter, Chipmunk, Pump, Music Box, Wrong Foot |

## Sections

| Section | What it covers |
|---|---|
| 2 | Sound: a lane is a sound; ten patches share one voice pool; engines come in families (Drum, Synth, Body, Sample) and are written for this chip |
| 3 | Rhythm: worlds propose hits, steps are the ground truth. Integers only, counter-based dice, CYCLE restores a world's state, Energy cuts by rank outside the world |
| 4 | Modulation: world readings move sounds through a sound's movers (MOD), applied last, inside the engine |
| 5 | The panel: nine page keys as When (WORLD, NOTES, STEPS), What (EXCITE, BODY, COLOUR), Where (MOD, FX, MIX). Everything lands on the bar line, or the line LANDS says; SHIFT means everybody |
| 6 | Performance: a value is saved, then Ground, card, TEMP and step lock, with listens last. The interrupt applies landings from a queue. No landing waits for the card |
| 7 | Content: what may ship and under which licence (now `docs/RELEASE_LICENSING.md`) |
| 8.1 | The order things were proved in: history |
| 10.1 | The L rules above |
| 11, 11.2, 11.3 | The depth rule. One key is one place; its first face is the most visual and playable; pressing the key again goes home. One face is best, three is a soft ceiling (`cap::kFacesPerKey`). 11.3 is the key map |
| 11.4, 11.5 | Where cut pages went, and the tests that hold the rule |
| 12, 12.1, 12.1a | Effects: three slots of a lane's own (#1193, in place of the two inserts), two shared send slots, one PUNCH on the mix. An effect holds several models and one runs at a time; the eight knobs mean the same in every model, CHARACTER is the model's own |
| 12.2 | How effects are played: THROW, PUNCH. The FX desk and SLOTS are gone: FX is one lane's slots, and SHIFT + FX the two effects every lane shares |
| 12.3 | Every effect that is awake fits in 5 units together; an amp is priced as lanes. Measured costs: `docs/LEDGER.md` |
| 13 | A project is one file that holds all it plays, so only loading reads the card |
| 13.1 | The song row: Grounds in the order they play, how many times, and the changes that land inside them |
| 13.2 | HAND: the three places, the ten hand cards, a cursor that picks one |
| 13.3 | Round, takes and recorded knob moves on the song row |
| 14, 14.2 | Harmony: one chord the whole band hears. PITCH says how a lane follows: FREE, KEY (a degree of the scale), CHORD (a chord tone), or AUTO by the sound's role. STRAY lets a note land one step off |
| 14.3 | A Ground's progression: chord slots as degrees, RATE, LENGTH, WANDER, BORROW from the parallel scale, and what moves it on |
| 14.4 | A world's hit value becomes melody through BASE and RANGE |
| 14.5 | Playing harmony: hold HARMONY and the lane keys are chords, NOTES and they are notes; REC writes them; TURNAROUND |
| 14.6, 14.7 | Libraries of progressions; what harmony costs (a table lookup when a note starts) |
| 15 | Phrases: a lane's worth of steps, read-only, scrolled while the band plays. PRINT makes one your own |
| 16, 16.1 | Sound content: what a set of sounds is for |
| 16.2 | Ten roles, tags on sounds and not on lanes. They set defaults, what AUTO means, and which card reaches a lane |
| 16.3 | A sound is one lane's settings, a preset is a saved sound, a kit is ten sounds and the effect slots, a pack is what ships together |
| 16.5 | A player's own samples: folders, tags, the hot set of alternates held in memory |
| 16.7 | Licences: only sources that let the sounds ship, each with its line of provenance |
| 16.7a | A kit names three or four alternates for each role |
| 16.8 | The checks a library passes, E1 to E11: `tools/engine_presets.py` explains the ones it runs |
| 16.11 | The palette's three poles: Dust (old, organic, awkward), Haunt (smooth, haunting), Glitch (hyperpop). A Starter pairs two |
| 17 | What the device does, what the card carries, what repo scripts bake. The browser build is a demo and a test |
| 18 | The name, wordmark, world emblems and the start-up picture |

`design-audit 03`, `04` and `05` were reviews of the first draft: worlds, the panel, and performance with the file format. What
they settled is in the code beside the citation.
