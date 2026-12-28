# MIDI DIN control

Why MIDI and SYNC behave as they do. How a player uses them is the manual's (MIDI). The settings of the four sockets are on CABLES, and belong to the
instrument: no song changes them, and they are kept in `MY FOLLY/CABLES.TXT` (`app/Wires.h`). What a lane sends is on LANES, and is the song's (`Sound::out`,
`app/Model.h`).

The map below works on **every channel**. Notes, pitch bend (two semitones either way), the mod wheel and the sustain pedal go to the lanes. The bend moves
notes that already sound on every engine but STRING; GRAIN bends with its next grains.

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

- **Off is not empty.** A shared effect switched off stops hearing the lanes, and what it holds rings out. An amp switched off fades out. The song's knobs
  keep their values.
- **The switches belong to the device, not the song.** They hold across Grounds and loads until the controller flips them back, and all are on at the start.
- **A MIDI throw is a latch.** FX held and the lane key lets it go too.
- CC 69 is the HX Stomp's snapshot convention, so its switchers pick Grounds as they are.

## Notes in

- KEYS PLAY starts as `LANE ON SCREEN`, so nothing has to be set. Pads on channel 10 still play the drum lanes by their notes. On `BY CHANNEL` each lane
  answers its own channel (HEARS), and a channel no lane is on plays the lane on screen. A held key ends on the lane where it began.
- Recorded with REC while the Ground plays, a step holds one note: of keys struck together the last one stays. On a lane that follows the key or the chord,
  the nearest scale step or chord tone is kept. Slices are not written.

## What a lane sends

- **SENDS TO** at `SAME` is the channel the lane hears on. Lanes 8 to 10 start on channel 10 with the drums, so when one of them shares it and plays a tune,
  `SAME` is a channel no lane is on: 8, 9, 11, or the next free one (`app/MidiMap.h`). An exported MIDI file uses the same channels. A channel the player
  chose is used as it is.
- **AS NOTE** at `AS PLAYED` sends the tune, or the lane's TRIG NOTE where lanes share a channel. Its first click is the lane's drum as General MIDI numbers
  it.
- **PLAYS** at `OUT ONLY` sends a keyboard that plays the lane on to the lane's channel, with its bend, wheel and pressure, unless THRU has sent it on that
  channel already. At `HERE + OUT` only what the song plays goes out: the keyboard goes on with THRU.
- **PATCH** sends a Program Change once the knob (or SENDS TO's) has rested 0.4 s, and when a song brings another. Never again by itself: a synth that hears
  its program once more loads it afresh, and what was turned on it is gone. A pedal that sends that very program on that channel changes nothing here: with
  SONG CHANGE on, give it another channel.
- A muted lane sends nothing.

## Who leads

CLOCK IN and PULSES IN start on `IGNORE`, because many keyboards send a clock all the time. A START ignored for that reason is told on screen. **Whoever
starts first leads, until STOP:**

- The other machine's START leads Folly.
- PLAY joins a MIDI clock that is running already. With none there, Folly plays by itself and leads.
- Pulses have no START. With PULSES IN on `FOLLOW` and no MIDI clock, PLAY waits for the first one.
- While Folly leads, another machine's START, STOP and clock do nothing, and the START is told.

Following, the song keeps its own tempo: TEMPO still turns that one.

START plays the song if the song's page (nine dots + L) is open, and loops the Ground on show from any other page. On pulses, PLAY on the song's page plays the song. STOP and
CONTINUE go on where the song was. A Song Position Pointer takes the song to the slot, the time round and the step, with the mutes, cards and FILL it would
have there; past the end of a song that stops, Folly is silent.

When pulses come back after three or more are left out (and a fifth of a second), Folly begins again at step 1 with the other machine. A tempo that falls to
under a third from one pulse to the next looks the same, and does the same. A Ground, a slot or a song picked in the silence comes in with that step 1.

Two seconds after the leader's last tick, or before the first pulse, the transport says `WAITS ON MIDI` or `WAITS ON SYNC`. `IGNORE` then lets Folly go on
alone from the step it was on. While the leader still ticks, `IGNORE` waits for STOP, so a slip of the knob doesn't part Folly from the drummer. Turned to
`FOLLOW` while Folly plays, they count from the next STOP.

**RATE IN and RATE OUT** are pulses to a quarter note. A rate can't be heard from the pulses, so it has to be set: 2 for volcas and Pocket Operators, 24 for
DIN sync. Under four a beat, the steps between fall evenly. Following at another rate than RATE OUT, the pulses out are worked out from the last one in.

## What MIDI OUT sends

- Leading, START, STOP and a clock (24 ticks a beat) that stays with the steps through every change of tempo, Ground and song. Swing is not in the clock.
  Following a MIDI clock, what comes in is passed on; following pulses, they go out as a clock. Folly's own PLAY and STOP go out too.
- SENDS turned while Folly plays: without START in it, the machine after this one is sent a STOP; with it again, it starts on the next bar.
- **THRU** sends on notes and controls but no clock: Folly sends its own, or the one it follows. A note's end goes on if its start did, also after THRU is
  turned off. Turned off, it puts the pedals and bends it passed on back at rest.
- **STOP while nothing plays** lets go of every key and pedal still held from outside, here and on the machine THRU goes to: a cable pulled under a key never
  sends that key's end.

**OUT cabled into IN**, straight or through a machine with its own THRU, brings Folly's own messages back. They never lead it, and what a lane sent never goes
out again. When eight notes or controls in a row have come back in the order they went, the screen says `OUT GOES INTO IN` and from then on each start is
dropped as it returns, so no lane plays twice; an end never is (`midi/Echo.h`). Ticks alone prove nothing: another machine's are the same. What stays open:

- With THRU on, a key that comes back after more than about 25 ms (by a computer that echoes) while no lane sends notes goes round until one does. Turn THRU
  off.
- In a loop that is known, a key struck as hard as the same one that went out in the last third of a second is taken for its echo.
- The same key again within 25 ms, as hard, is heard and may not go through THRU.

## A keyboard that sets the chord

Notes on the channel CHORDS ON names (**16** from the start) are the chord every KEY and CHORD lane follows, unless a lane is on that channel. Any keyboard
does the same while HARMONY's key is held.

- **One finger** is the chord built on that note. **More** are the chord of the key they fit best: a seventh, a ninth or an inversion is still its chord.
  Notes from the parallel major or minor give a borrowed chord (D F# A in A minor is IV borrowed). Notes that fit neither say NO CHORD IN KEY and change
  nothing.
- **Playing**, the chord sounds from the next bar line (or the line LANDS says) and stays while any of its keys is held. Let go before the bar's last
  beat and the Ground's own chords go on. With REC on, each bar held is written into the Ground's chords.
- **Stopped**, a chord is written at HARMONY's slot cursor when a finger lifts, and the cursor moves on.

## Chords in a MIDI file

A chord part in `/PHRASES` (most of its hits are three notes or more, or it sits in a `CHORD` folder) keeps its chords beside its rhythm: one a bar, up to
eight bars, a loop inside them once. They are read in the song's key, when Folly starts and at each load; change KEY later and the chords move with it.

## Teach a controller a knob

Hold HARMONY's key, turn the knob, then move the controller. The list is the instrument's, in `MY FOLLY/MIDI.TXT`, written once Folly stops.

- **Which knobs:** the ones that play. A list that picks a sample or a wave, an effect's MODEL, tempo or a step's own values say NO CONTROLLER FOR it, and a
  controller from the table above that is moved next does nothing until it rests: it was meant for that knob.
- **Which controllers:** any CC but 1, 64, 96 to 101 (NRPN and RPN) and 120 up, on the channel it was taught on. One from the table above can learn too, and
  then does only that on that channel. Of a 14-bit fader's two, the coarse one is taught and the fine one left out.
- **What it remembers:** the lane and the knob, not the page. A knob of an engine the lane no longer plays waits until that engine is back. A World's knob is
  that knob of whatever World is in the slot, on the Ground that plays.
- **0 to 127 is the whole knob**, travelled as a hand turns it: small steps where small steps are heard, and 64 is the rest of a knob that rests in the
  middle. It jumps to where the controller is. Under TEMP its moves go home on release, and UNDO takes a sweep back as one.
- One controller a knob, one knob a controller, 32 in all.

## MORPH: a pedal into the last TEMP hold

The pedal goes from the song at home to where the last TEMP hold had turned its knobs.

- It is TEMP, held by the pedal: saves, recordings and UNDO take the song as it is with the pedal at the bottom. Press TEMP while the pedal is down and the
  hand has it.
- A knob turned by hand while the pedal is down stays there. The pedal has it again the next time it leaves the bottom.
- The next TEMP hold that turns something replaces it. Loading a song empties it. A turned knob of an engine the lane no longer plays stays where it is.
- HARMONY's key and TEMP, then the small ring instead of a controller, forgets the one taught.
