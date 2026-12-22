# MIDI DIN control

A pedalboard switcher or a MIDI controller on the **MIDI IN** socket can change projects, Grounds and the effects
while you play. The map is fixed and works on **every channel**. Notes, pitch bend, the mod wheel and the sustain pedal
still go to the lanes by their channels, as before (PROJECT > MIDI).

| Message | Does | Values |
|---|---|---|
| Program Change *n* | loads card slot *n* + 1, as LOAD does (what plays stops; one undo takes it back) | 0–29 (slots 1–30); higher is ignored |
| CC 69 | picks Ground *value* + 1. Playing, it waits for the end of the Ground that plays | 0–15; higher is ignored |
| CC 85 | send slot A on or off | 0–63 off, 64–127 on |
| CC 86 | send slot B on or off | 0–63 off, 64–127 on |
| CC 87 | PUNCH (the FX desk's last knob) | 64 is the centre (off). FILTER: below closes a low-pass, above opens a high-pass. REPEAT: above loops what just played, below the same as triplets. TAPE: below stops the tape, above makes it wobble |
| CC 20–29 | THROW lane 1–10 into send slot A | thrown while 64–127; 0–63 lets it go |
| CC 102–111 | lane 1–10's INSERT (its amp) on or off | 0–63 off, 64–127 on |

- **Off is not empty.** A send slot switched off stops hearing the lanes, and its echoes and reverb tail ring out. An
  insert switched off fades its amp out. Neither changes the project: the knobs keep their values, and switching on
  brings them back.
- **The switches belong to the device, not the song.** They hold across Grounds and project loads until the controller
  flips them back, and every switch is on when the instrument starts. The screen says each change as it happens.
- **A MIDI throw is a latch.** The FX page shows it; FX + the lane key lets it go too.
- CC 69 follows the HX Stomp's snapshot convention, so its switchers' snapshot buttons pick Grounds as they are.

## Following another machine's clock

SETUP's CLOCK on `MIDI` (the MIDI IN socket) or `SYNC` (pulses): the steps, the delay and the tempo on screen follow what
comes in. The song keeps its own tempo: TEMPO still turns that one, and it is what you hear with CLOCK back on `INT`.

## A keyboard that sets the chord

Notes on **channel 16** don't play a lane: they are the chord every KEY and CHORD lane follows. (If you put a lane on
channel 16, it has the channel back.) A keyboard stuck on another channel does the same while HARMONY is held.

- **One finger** is the chord built on that note. **More** are the chord of the key they fit best: a seventh, a ninth or an
  inversion is still its chord. Notes from the parallel major or minor give a borrowed chord (D F# A in A minor is IV
  borrowed). Notes that fit neither say NO CHORD IN KEY and change nothing.
- **Playing**, the chord sounds from the next bar line (SHIFT held: from the next step) and stays while you hold any of its
  keys. Let go before the bar's last beat and the Ground's own chords go on. With REC on, each bar you hold is written
  into the Ground's progression.
- **Stopped**, a chord is written at HARMONY's slot cursor when you lift a finger, and the cursor moves on.

## Chords in a MIDI file

A chord part in `/PHRASES` (most of its hits are three notes or more, or it sits in a `CHORD` folder) keeps its chords
beside its rhythm: one a bar, up to eight bars, a loop inside them once. On SOURCE, with that phrase on the lane, the
screen lists them and **three bars** puts them in the Ground's progression (UNDO brings the old ones back). They are read
in the song's key, when Folly starts and at each load. Change KEY later and the chords move with it.

Not yet: THROW into slot B, learning a CC by holding a knob, and a MORPH CC that sweeps the effects toward the next
Ground (`research/effects-multifx-borrow.md`, B6 and B7).
