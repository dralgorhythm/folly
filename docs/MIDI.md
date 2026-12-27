# MIDI DIN control

How the four sockets are used is on CABLES (nine dots + top right F), and with KNOBS held (`app/Wires.h`). It belongs to the instrument: no song changes it, and it is kept
in `MY FOLLY/CABLES.TXT`. On CABLES, UNDO takes back the last turn there (a run of turns within a second is one), and CLEAR, pressed
again when it asks, puts every socket as a new instrument has it. Anywhere else UNDO is the song's: straight after one of these knobs it says so, and what in the song it would take back if pressed again.

What comes in on the **MIDI IN** socket and what goes out of MIDI OUT, and why it behaves as it does; the words for players are the manual's (MIDI). The map
below works on **every channel**, and any other controller can be taught a knob. Notes, pitch bend, the mod wheel and the sustain pedal go to the lanes by their
channels (HEARS on LANES) or to the lane on screen (KEYS PLAY). The bend is two semitones either way. It moves notes that already sound on every engine but STRING; GRAIN bends with its
next grains.

| Message | Does | Values |
|---|---|---|
| Program Change *n* | with SONG CHANGE on (it starts OFF: many keyboards send one with every patch), loads card slot *n* + 1, as LOAD does: while a song plays, the new one comes in on the bar. One undo takes it back. Of a slot that has two songs, as saved and with your changes, it always brings the one with your changes. If that is the song you are on and you have changed it since, it plays on as it is. During a take or an export, what plays stops first. While the REC screen waits for a sound, records or holds a recording, no song is loaded unless one is playing, and the screen says so | 0–29 (slots 1–30); higher is ignored |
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

## Which lane a keyboard plays

KEYS PLAY starts as `LANE ON SCREEN`: a keyboard on any channel plays the lane you are looking at, so nothing has to be set. Pads on channel 10 still play the drum
lanes by their notes. On `BY CHANNEL` each lane answers its own channel (HEARS), for a sequencer that plays several lanes at once; a channel no lane is on plays the lane on
screen. A held key ends on the lane where it began.

## What a lane sends

LANES (nine dots + top right F, then FACE ON) has it, and it is the song's (`Sound::out`, app/Model.h). Every setting starts as nothing changed, so an older song sends what it
always did.

- **SENDS TO** is the channel its notes go out on. The first click goes on from the channel it shows. `SAME` is the one it hears on, or a free one for a tune on lanes 8 to 10 (app/MidiMap.h).
- **AS NOTE** sends every hit as one note, for a machine that has a sound on each. The first click is the lane's drum as General MIDI numbers it (a kick 36, a snare 38, a hat 42). `AS PLAYED` sends the tune, or the lane's TRIG NOTE where lanes share a channel. CLEAR held and the knob turned goes straight back to it, and so for the other three.
- **PLAYS**: `HERE + OUT`, `OUT ONLY` or `HERE ONLY`. A lane on `OUT ONLY` is silent here (its lane key says so, and HOME draws its shutters), and a keyboard that plays it is sent on to the machine on the lane's channel, with its bend, wheel and pressure;
  with THRU on and the keyboard on that same channel, THRU has sent it already. A lane on `HERE + OUT` sends out what the song plays, not what a keyboard plays: the keyboard goes on with THRU.
- **PATCH** sends a Program Change on the lane's channel: when the knob has rested (0.4 s; so has SENDS TO's) and when a song brings another, and never again by itself: a synth
  that hears its program once more loads it afresh, and what was turned on it is gone. One switched on late gets it when PATCH is turned away and back. `LEAVE` sends none.
  A machine that answers with the same message changes nothing here, and neither does a pedal that sends that very program on that channel: with SONG CHANGE on, give it
  another channel.

A muted lane sends nothing.

## Who leads

CLOCK IN on `FOLLOW` listens to the MIDI IN socket's clock, PULSES IN on `FOLLOW` to the SYNC IN socket's pulses. Both start on `IGNORE`, because many keyboards send
a clock all the time; a START that comes in then is told on screen (`START IGNORED: CLOCK IN`). **Whoever starts first leads, until STOP:**

- The other machine's START leads Folly.
- PLAY joins a MIDI clock that is running already. With none there, Folly plays by itself and leads.
- Pulses have no START. With PULSES IN on `FOLLOW` and no MIDI clock, PLAY waits for the first one.
- While Folly leads, another machine's START, STOP and clock do nothing, and the START is told (`FOLLY LEADS: STOP FIRST`). After STOP it is open again.

Following, the steps, the delay and the tempo on screen follow what comes in. The song keeps its own tempo: TEMPO still turns that one.

On a MIDI clock, START plays the song from the slot picked if the song's page (nine dots + L) is open, and loops the Ground on show from any other page. STOP and CONTINUE go on where the
song was. A machine that says where it is (Song Position Pointer) takes the song there: the slot, the time round and the step, with the mutes, cards and FILL it would
have there. Past the end of a song that stops, Folly is silent. On pulses, PLAY on the song's page plays the song.

When pulses come back after three or more are left out (and a fifth of a second), Folly begins again at step 1 with the other machine. A tempo that falls to under
a third from one pulse to the next looks the same, and does the same.

A Ground, a slot or a song you pick while the other machine is silent comes in with step 1 when it starts again.

While the machine that leads is silent, two seconds after its last tick or before the first pulse, the transport at the bottom of every page says `WAITS ON MIDI` or
`WAITS ON SYNC`. If its cable comes out, turn CLOCK IN or PULSES IN back to `IGNORE`: Folly goes on alone from the step it was on.
While it still ticks, `IGNORE` waits for STOP (CABLES says `leads until STOP`), so a slip of the knob doesn't part Folly from the drummer. Turned to `FOLLOW` while Folly
plays, they count from the next STOP.

**RATE IN and RATE OUT** are pulses to a quarter note: 1, 2, 4, 8, 24 or 48. A rate can't be heard from the pulses, so it has to be set. Two is what volcas and Pocket
Operators use, 24 is DIN sync. Under four a beat, the steps between two pulses fall evenly between them. PULSES OUT sends them `WITH PLAY`, `ALWAYS` (while stopped at
the tempo it would play) or not at all. Following pulses at another rate than RATE OUT, the pulses out are worked out from the last one in.

## What MIDI OUT sends

SENDS says which of these go out: `ALL`, `CLOCK+START` (a drum machine that follows Folly and plays its own pattern), `NOTES+CLOCK`, `NOTES` or none.

Leading, START, STOP and a clock (24 ticks a beat) that stays with the steps through every change of tempo, Ground and song. Swing is not in the clock. Following a
MIDI clock, what comes in is passed on; following pulses, they go out as a clock. PLAY and STOP on Folly go on to the machine after it as well.

A lane sends the notes it plays on its MIDI CH. Lanes that share a channel each send one trigger note, so drums on channel 10 play a drum machine.

Lanes 8 to 10 start on channel 10. While one of them shares it with another lane and plays a tune (a bass, chords, a lead, a pad, or a synth with no role), its own notes go out on a
channel no lane is on: 8, 9 or 11, or the next free one. The MIDI page (nine dots + top right F) shows it. A MIDI CH you choose is used as it is, and the exported MIDI file has the same notes on the
same channels.

**THRU** sends on what comes in at MIDI IN, notes and controls but no clock (Folly sends its own, or the one it follows). A note's end goes on if its start did, also after
THRU is turned off.

SENDS turned while Folly plays: without START in it, the machine after this one is sent a STOP; with it again, it starts on the next bar.

**STOP while nothing plays** lets go of every key and pedal still held from outside, here and on the machine THRU goes to. A cable pulled under a key never sends that
key's end. THRU turned off puts the pedals and bends it passed on back at rest.

**OUT cabled into IN**, straight or through a machine with its own THRU, brings Folly's own messages back. They never lead it, and what a lane sent never goes out
again. When eight notes or controls in a row have come back in the order they went, the screen says `OUT GOES INTO IN` and from then on each start is dropped as it
returns, so no lane plays twice; an end never is (`midi/Echo.h`). Ticks alone prove nothing: another machine's are the same.

- **With THRU on:** a key that comes back the long way round (more than about 25 ms, by a computer that echoes) while no lane sends notes goes round until one does (#2111). Turn THRU off.
- **A key you strike yourself** is heard, but for one case: in a loop that is known, the same key as hard as one that went out in the last third of a second is taken for its echo.
- **The same key again within 25 ms**, as hard, is heard and may not go through THRU.

## A keyboard that sets the chord

Notes on the channel CHORDS ON names (KNOBS held on CABLES; **16** from the start, or OFF) are the chord every KEY and CHORD lane follows, unless a lane is on that channel. A keyboard stuck on another channel does the same while
HARMONY's key is held.

- **One finger** is the chord built on that note. **More** are the chord of the key they fit best: a seventh, a ninth or an inversion is still its chord. Notes from the
  parallel major or minor give a borrowed chord (D F# A in A minor is IV borrowed). Notes that fit neither say NO CHORD IN KEY and change nothing.
- **Playing**, the chord sounds from the next bar line (or the line LANDS says) and stays while you hold any of its keys. Let go before the bar's last beat and
  the Ground's own chords go on. With REC on, each bar you hold is written into the Ground's chords.
- **Stopped**, a chord is written at HARMONY's slot cursor when you lift a finger, and the cursor moves on. The lanes that play chords sound it, a step long.

## Chords in a MIDI file

A chord part in `/PHRASES` (most of its hits are three notes or more, or it sits in a `CHORD` folder) keeps its chords beside its rhythm: one a bar, up to eight bars, a
loop inside them once. On STEPS, with that phrase on the lane, the screen lists them and OK (three bars) puts them in the Ground (UNDO brings the old ones back).
They are read in the song's key, when Folly starts and at each load; change KEY later and the chords move with it.

## Teach a controller a knob

Hold HARMONY's key, turn the knob, then move the controller. The knob itself stays where it was while you teach it.

- **Which knobs:** the ones that play. A sound's engine and COLOUR knobs, every knob on a sampler lane's pages but the sample itself, a mover's DEPTH, the effects, a World's
  knobs, a lane's THIN, the master. A list that picks a sample or a wave, an effect's MODEL, tempo or a step's own values say NO CONTROLLER FOR it, and
  a controller from the table above that you move next does nothing until it rests: it was meant for that knob.
- **Which controllers:** any CC but 1, 64 and 120 up, on the channel it was taught on: the same CC on another channel is another controller. One of the CCs in the table above can learn too,
  and then does only that on that channel.
- **A fader of 14 bits** sends two controllers: the coarse one is taught, the fine one is left out. NRPN and RPN numbers (CC 96 to 101) teach nothing.
- **What it remembers:** the lane and the knob, not the page. A knob of an engine the lane no longer plays waits until that engine is back. A World's knob is that knob of
  whatever World is in the slot, on the Ground that plays.
- **0 to 127 is the whole knob**, travelled as your hand turns it: a level or a time moves in small steps where small steps are heard. A knob with its rest in the middle
  rests at 64. It jumps to where the controller is.
- **TEMP held**, a controller's moves go home on release like any knob's. UNDO takes a sweep back as one.
- **To forget:** hold HARMONY's key, turn the knob, press the small ring. A knob that has none says so, and the lane keeps its steps.
- One controller a knob, one knob a controller, 32 in all. TAUGHT (nine dots + top right F, then FACE ON twice) lists them, each by the name and the page the knob has on the panel; one that has learned nothing is named at the foot with its job from the table above, if it has one; a controller that is moved comes to its row, and CLEAR, pressed again when it asks, forgets the row (UNDO, straight after, brings it back). The knob beside ROW is the row's own, so it can be set from there; the mark on a row's bar is where that knob stands, the bar where its controller does. They belong to the instrument, not the song, and are kept in `MY FOLLY/MIDI.TXT` (written once you stop).

## MORPH: a pedal into your last TEMP hold

Turn knobs with TEMP held and let go: everything goes home, and the pedal has that hold. At the bottom the song is at home, at the top every knob is where you had turned
it, and between them they all move together.

- It is TEMP, held by the pedal, and you can leave it part way: saves, recordings and UNDO take the song as it is with the pedal at the bottom. Press TEMP while the pedal
  is down and your hand has it.
- A knob you turn by hand while the pedal is down stays where you put it. The pedal has it again the next time it leaves the bottom.
- The next TEMP hold that turns something replaces it. Loading a song empties it. A turned knob of an engine the lane no longer plays stays where it is.
- For another controller than CC 89, hold HARMONY's key, press TEMP, move the controller. The small ring instead forgets it.
