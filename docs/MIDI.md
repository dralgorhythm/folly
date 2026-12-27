# MIDI DIN control

What comes in on the **MIDI IN** socket and what goes out of MIDI OUT, and why it behaves as it does; the words for players are the manual's (MIDI). The map
below works on **every channel**, and any other controller can be taught a knob. Notes, pitch bend, the mod wheel and the sustain pedal go to the lanes by their
channels (INFO's SETUP, − for a lane's). The bend is two semitones either way. It moves notes that already sound on every engine but STRING; GRAIN bends with its
next grains.

| Message | Does | Values |
|---|---|---|
| Program Change *n* | loads card slot *n* + 1, as LOAD does: while a song plays, the new one comes in on the bar. One undo takes it back. Of a slot that has two songs, as saved and with your changes, it always brings the one with your changes. If that is the song you are on and you have changed it since, it plays on as it is. During a take or an export, what plays stops first. While the REC screen waits for a sound, records or holds a recording, no song is loaded unless one is playing, and the screen says so | 0–29 (slots 1–30); higher is ignored |
| CC 69 | picks Ground *value* + 1. Playing, it waits for the end of the Ground that plays | 0–15; higher is ignored |
| CC 85 | the first shared effect on or off (DELAY, unless you change it) | 0–63 off, 64–127 on |
| CC 86 | the second shared effect on or off (REVERB, unless you change it) | 0–63 off, 64–127 on |
| CC 87 | FILTER on everything, as SHIFT + COLOUR shows it; its MODEL makes it REPEAT or TAPE | 64 is the centre (off). FILTER: below closes a low-pass, above opens a high-pass. REPEAT: above loops what just played, below the same as triplets. TAPE: below stops the tape, above makes it wobble |
| CC 20–29 | THROW lane 1–10 into the first shared effect | thrown while 64–127; 0–63 lets it go |
| CC 52–61 | THROW lane 1–10 into the second | the same |
| CC 89 | MORPH: a pedal between the song at home and what the last TEMP hold turned | 0 home, 127 all the way |
| CC 102–111 | lane 1–10's AMP on or off | 0–63 off, 64–127 on |

- **Off is not empty.** A shared effect switched off stops hearing the lanes, and what it holds rings out. An amp switched off fades out. Neither changes the song:
  the knobs keep their values, and switching on brings them back.
- **The switches belong to the device, not the song.** They hold across Grounds and loads until the controller flips them back, and every switch is on when the
  instrument starts. The screen says each change as it happens.
- **A MIDI throw is a latch.** The strip at the top of every page marks it; FX held and the lane key lets it go too.
- CC 69 follows the HX Stomp's snapshot convention, so its switchers' snapshot buttons pick Grounds as they are.

## Recording a keyboard

With REC on while the Ground plays, a keyboard's notes are written on its lane's steps: where they fell, as hard and as long as you played them. Its lane is the one
on its MIDI CH; on a channel no lane has, it is the lane on screen. A step holds one note, so of keys struck together the last one stays. On a lane that follows
the key or the chord, the nearest scale step or chord tone is kept. Drum pads that share a channel write a hit on the lane of their note. UNDO takes the whole take
back. Slices are not written.

## Following another machine's clock

INFO's CLOCK on `MIDI` (the MIDI IN socket) or `SYNC` (pulses): the steps, the delay and the tempo on screen follow what comes in. The song keeps its own tempo:
TEMPO still turns that one, and it is what you hear with CLOCK back on `INT`. A song that comes in on the bar while another plays keeps the CLOCK you are playing
with.

On `MIDI`, START plays the song from the slot picked if DECK's SONG is open, and loops the Ground on show from any other page. STOP and CONTINUE go on where the
song was. A machine that says where it is (Song Position Pointer) takes the song there: the slot, the time round and the step, with the mutes, cards and FILL it would
have there. Past the end of a song that stops, Folly is silent. On `SYNC`, PLAY on DECK's SONG plays the song.

On `SYNC` there is no START to hear. When the pulses come back after three or more are left out, Folly begins again at step 1 with the other machine. A tempo that falls to under
a third from one pulse to the next looks the same, and does the same.

A Ground, a slot or a song you pick while the other machine is silent comes in with step 1 when it starts again.

Until the first clock or pulse comes, and again two seconds after the last one, the transport at the bottom of every page says `WAITS ON MIDI` or `WAITS ON SYNC`. CLOCK is saved with
the song: one loaded while Folly is stopped brings its own, and says so when it is another.

If the other machine stops for good or its cable comes out, turn CLOCK to `INT`: Folly goes on alone from the step it was on.

## What MIDI OUT sends

On `INT`, START, STOP and a clock (24 ticks a beat) that stays with the steps through every change of tempo, Ground and song. Swing is not in the clock. Following a
MIDI clock, what comes in is passed on; on `SYNC` the pulses go out as a clock, twelve ticks each. PLAY and STOP on Folly go on to the machine after it as well.

A lane sends the notes it plays on its MIDI CH. Lanes that share a channel each send one trigger note, so drums on channel 10 play a drum machine.

Lanes 8 to 10 start on channel 10. While one of them shares it with another lane and plays a tune (a bass, chords, a lead, a pad, or a synth with no role), its own notes go out on a
channel no lane is on: 8, 9 or 11, or the next free one. INFO shows it. A MIDI CH you choose is used as it is, and the exported MIDI file has the same notes on the
same channels.

## A keyboard that sets the chord

Notes on **channel 16** are the chord every KEY and CHORD lane follows, unless a lane is on that channel. A keyboard stuck on another channel does the same while
INFO's key is held.

- **One finger** is the chord built on that note. **More** are the chord of the key they fit best: a seventh, a ninth or an inversion is still its chord. Notes from the
  parallel major or minor give a borrowed chord (D F# A in A minor is IV borrowed). Notes that fit neither say NO CHORD IN KEY and change nothing.
- **Playing**, the chord sounds from the next bar line (SHIFT held: from the next step) and stays while you hold any of its keys. Let go before the bar's last beat and
  the Ground's own chords go on. With REC on, each bar you hold is written into the Ground's chords.
- **Stopped**, a chord is written at HARMONY's slot cursor when you lift a finger, and the cursor moves on. The lanes that play chords sound it, a step long.

## Chords in a MIDI file

A chord part in `/PHRASES` (most of its hits are three notes or more, or it sits in a `CHORD` folder) keeps its chords beside its rhythm: one a bar, up to eight bars, a
loop inside them once. On STEPS, with that phrase on the lane, the screen lists them and OK (three bars) puts them in the Ground (UNDO brings the old ones back).
They are read in the song's key, when Folly starts and at each load; change KEY later and the chords move with it.

## Teach a controller a knob

Hold INFO's key, turn the knob, then move the controller. The knob itself stays where it was while you teach it.

- **Which knobs:** the ones that play. A sound's engine and COLOUR knobs, every knob on a sampler lane's pages but the sample itself, a mover's DEPTH, the effects, a World's
  knobs, a lane's THIN, the master. A list that picks a sample or a wave, an effect's MODEL, tempo or a step's own values say NO CONTROLLER FOR it.
- **Which controllers:** any CC but 1, 64 and 120 up, on the channel it was taught on: the same CC on another channel is another controller. One of the CCs in the table above can learn too,
  and then does only that on that channel.
- **What it remembers:** the lane and the knob, not the page. A knob of an engine the lane no longer plays waits until that engine is back. A World's knob is that knob of
  whatever World is in the slot, on the Ground that plays.
- **0 to 127 is the whole knob**, travelled as your hand turns it: a level or a time moves in small steps where small steps are heard. A knob with its rest in the middle
  rests at 64. It jumps to where the controller is.
- **TEMP held**, a controller's moves go home on release like any knob's. UNDO takes a sweep back as one.
- **To forget:** hold INFO's key, turn the knob, press the small ring. A knob that has none says so, and the lane keeps its steps.
- One controller a knob, one knob a controller, 32 in all. They belong to the instrument, not the song, and are kept in `MY FOLLY/MIDI.TXT` (written once you stop).

## MORPH: a pedal into your last TEMP hold

Turn knobs with TEMP held and let go: everything goes home, and the pedal has that hold. At the bottom the song is at home, at the top every knob is where you had turned
it, and between them they all move together.

- It is TEMP, held by the pedal, and you can leave it part way: saves, recordings and UNDO take the song as it is with the pedal at the bottom. Press TEMP while the pedal
  is down and your hand has it.
- A knob you turn by hand while the pedal is down stays where you put it. The pedal has it again the next time it leaves the bottom.
- The next TEMP hold that turns something replaces it. Loading a song empties it. A turned knob of an engine the lane no longer plays stays where it is.
- For another controller than CC 89, hold INFO's key, press TEMP, move the controller. The small ring instead forgets it.
