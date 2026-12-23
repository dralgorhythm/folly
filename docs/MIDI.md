# MIDI DIN control

A pedalboard switcher or a MIDI controller on the **MIDI IN** socket can change projects, Grounds and the effects
while you play. The map below works on **every channel**, and any
other controller can be taught a knob. Notes, pitch bend, the mod wheel and the sustain pedal
still go to the lanes by their channels, as before (PROJECT > MIDI). The bend is two semitones either way. It moves
notes that already sound on every engine but STRING; GRAIN bends with its next grains.

| Message | Does | Values |
|---|---|---|
| Program Change *n* | loads card slot *n* + 1, as LOAD does (what plays stops; one undo takes it back) | 0–29 (slots 1–30); higher is ignored |
| CC 69 | picks Ground *value* + 1. Playing, it waits for the end of the Ground that plays | 0–15; higher is ignored |
| CC 85 | send slot A on or off | 0–63 off, 64–127 on |
| CC 86 | send slot B on or off | 0–63 off, 64–127 on |
| CC 87 | PUNCH (MIX, with the ring with a line held: FILTER, REPEAT or TAPE) | 64 is the centre (off). FILTER: below closes a low-pass, above opens a high-pass. REPEAT: above loops what just played, below the same as triplets. TAPE: below stops the tape, above makes it wobble |
| CC 20–29 | THROW lane 1–10 into send slot A | thrown while 64–127; 0–63 lets it go |
| CC 52–61 | THROW lane 1–10 into send slot B | the same |
| CC 89 | MORPH: a pedal between the song at home and what the last TEMP hold turned | 0 home, 127 all the way |
| CC 102–111 | lane 1–10's AMP on or off | 0–63 off, 64–127 on |

- **Off is not empty.** A send slot switched off stops hearing the lanes, and its echoes and reverb tail ring out. An
  insert switched off fades its amp out. Neither changes the project: the knobs keep their values, and switching on
  brings them back.
- **The switches belong to the device, not the song.** They hold across Grounds and project loads until the controller
  flips them back, and every switch is on when the instrument starts. The screen says each change as it happens.
- **A MIDI throw is a latch.** The FX page shows it; FX + the lane key lets it go too.
- CC 69 follows the HX Stomp's snapshot convention, so its switchers' snapshot buttons pick Grounds as they are.

## Recording a keyboard

With REC on while the Ground plays, the notes of a keyboard are written on its lane's steps: where they fell, as hard and as
long as you played them. Its lane is the one on its MIDI CH; on a channel no lane has, it is the lane on screen. A step holds one note, so of keys
struck together the last one stays. On a lane that follows the key or the chord, the nearest scale step or chord tone is kept. Drum pads that share a
channel write a hit on the lane of their note. UNDO takes the whole take back. Slices are not written.

## Following another machine's clock

SETUP's CLOCK on `MIDI` (the MIDI IN socket) or `SYNC` (pulses): the steps, the delay and the tempo on screen follow what
comes in. The song keeps its own tempo: TEMPO still turns that one, and it is what you hear with CLOCK back on `INT`.
A song that comes in on the bar while another plays keeps the CLOCK you are playing with, whatever it was saved with.

On `MIDI`, START plays the song from the slot picked if DECK's SONG page is open, and loops the Ground on show from any other page. STOP and CONTINUE go
on where the song was. A machine or a DAW that says where it is (Song Position Pointer) takes the song there: the slot, the time round and the step,
with the mutes, cards and FILL it would have there. Past the end of a song that stops, Folly is silent. On `SYNC`, PLAY on the SONG page plays the song.

If the other machine stops or its cable comes out, turn CLOCK to `INT`: Folly goes on alone from the step it was on.

## What MIDI OUT sends

On `INT`, START, STOP and a clock (24 ticks a beat) that stays with the steps through every change of tempo, Ground and song, so a drum machine
that follows it stays on the beat. Swing is not in the clock. Following a MIDI clock, what comes in is passed on. On `SYNC`,
the pulses go out as a clock, twelve ticks each. PLAY and STOP on Folly go on to the machine after it as well: it starts with Folly's first step.

A lane sends the notes it plays on its MIDI CH. Lanes that share a channel each send one trigger note, so drums on channel 10 play a drum machine.

Lanes 8 to 10 start on channel 10. While one of them is still there and plays a tune (a bass, chords, a lead, a pad, or a synth with no role), its
own notes go out on a channel no lane is on: 8, 9 or 11, or the next free one. INFO shows it. A MIDI CH you choose is used as it is, and the
exported MIDI file has the same notes on the same channels.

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

## Teach a controller a knob

Hold **HARMONY**, turn the knob you want, then move the controller. From then on that controller turns that knob. The knob
itself stays where it was while you teach it.

- **Which knobs:** the ones that play. A sound's engine and COLOUR knobs, every knob on a sampler lane's pages but the sample itself, MOD's DEPTHs, the effects, a world's knobs, the
  master. A list that picks a sample or a wave, a MODEL, tempo or a step's own values say NO CONTROLLER FOR it.
- **Which controllers:** any CC but 1, 64 and 120 up. One of the CCs in the table above can learn too, and then does only that.
- **What it remembers:** the lane and the knob, not the page. A knob of an engine the lane no longer plays waits until that
  engine is back. A world's knob is that knob of whatever world is in the slot, on the Ground that plays.
- **0 to 127 is the whole knob**, travelled as your hand turns it (BITS up is dirtier): a level or a time moves in small steps where small steps are heard. A knob with its rest in the middle rests at 64. It jumps to where the controller is.
- **TEMP held**, a controller's moves go home on release like any knob's. UNDO takes a sweep back as one.
- **To forget:** hold HARMONY, turn the knob, press the small ring.
- One controller a knob, one knob a controller, 32 in all. They belong to the instrument, not the song, and are kept on the
  card in `MY FOLLY/MIDI.TXT` (written once you stop). Delete the file to start over.

## MORPH: a pedal into your last TEMP hold

Hold **TEMP** (left S), turn as many knobs as you like, and let go: everything goes home. Now the pedal has that hold. At the
bottom the song is at home, at the top every knob is where you had turned it, and between them they all move together.

- It is TEMP, held by the pedal, and you can leave it part way: saves, recordings and UNDO all take the song as it is with
  the pedal at the bottom. Press TEMP while the pedal is down and your hand has it.
- A knob you turn by hand while the pedal is down is yours: it stays where you put it. The pedal has it again the next time
  it leaves the bottom.
- The next TEMP hold that turns something replaces it. Loading a song empties it.
- It works on whatever is still there: a turned knob of an engine the lane no longer plays stays where it is.
- For another controller than CC 89, hold HARMONY, press TEMP, move the controller. The small ring instead forgets it.
