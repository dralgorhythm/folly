---
# Getting started

## what | What Folly is

<p class="lead">Folly is free firmware for the Randomwaves Drumboy Pro, and it turns it into a groovebox: ten tracks of drums, synths and samples, a step sequencer, and small worlds that play on their own.</p>

- A **lane** is a track: one sound, its steps and its effects. There are ten.
- A **Ground** is a pattern: what all ten lanes play, with its own chords.
- A **world** is a generative sequencer: a pond of fireflies, a pile of sand, a ring road full of cars. It runs by its own rules and plays your lanes. When you like what it plays, one key turns it into steps.
- A **card** is a performance macro: a change you can play and take back. Your **hand** holds ten.

You don't need any of these to use a lane. You can play it like a drum pad or write its steps. You don't need a computer either, and the music keeps going while you work.

Folly builds on the original Drumboy Pro firmware by Randomwaves and on Nemesis by Ulf Sandfrost. It is an independent project, not made or supported by Randomwaves. {{ref:credits}} says whose work is in it.

> How to read this: {{key:PLAY}} is a key: the mark printed on it, then its name. Two keys can carry the same mark, so {{key:PROJECTS}} and {{key:FILL}} say where they are. {{knob:HOME/TEMPO}} is a knob, by its name on the screen. `WORDS LIKE THIS` are on the screen. {{key:SHIFT}} + {{key:OK}} means hold the first and press the second.

## words | Words you may know

If you come from another groovebox or a DAW, this is where to look. Find, in the contents, knows these words too.

{{names}}

## disclaimer | Read this first

{{install:PLEASE READ THIS FIRST}}

! One device so far: Folly has been tried on one Drumboy Pro, so you may hit a bug that nobody has seen yet. Keep your backup.

## install | Installing

:::web
It takes about ten minutes and a computer. [The install page](install.html) has every step for Windows and macOS, and the way back to the original firmware. The same steps are in the package, in `INSTALL.txt`, and in the PDF of this manual.
:::

:::paper
### What you need
{{install:WHAT YOU NEED}}

### What is in the package
{{install:WHAT IS IN THIS PACKAGE}}

### Installing on Windows
{{install:INSTALLING ON WINDOWS}}

### Installing on macOS
{{install:INSTALLING ON macOS}}

### Finishing, on both
{{install:FINISHING THE INSTALL, ON BOTH}}

### Updating
{{install:UPDATING TO A NEW VERSION}}

### Going back to the original firmware
{{install:GOING BACK TO THE ORIGINAL FIRMWARE}}

### If something goes wrong
{{install:IF SOMETHING GOES WRONG}}
:::

## play | Play it

{{shot:play_demo|Home. Ten lanes, the hits they play, and eight knobs.}}

1. Switch on. The first time, it's evening and somebody knocks ({{ref:finds}}). Press any key but a lane key to go on. The song `DEMO` is loaded.
2. Press {{key:PLAY}}.
3. Tap the lane keys. Each one plays its sound and picks its lane.
4. Hold {{key:FILL}} for a bar and let go. The band builds up, then drops back on the next bar.
5. Press {{key:FACE ON}}. The next Ground comes in when this one ends.
6. Tap lane key 3 and press {{key:WORLD}}. Those fireflies are playing that lane.
7. Turn `COUPLING` up. They start to blink together, and you hear it in the hat.

You can't break anything. To start again, load `DEMO` from {{key:PROJECTS}}, or hold {{key:SHIFT}} while you switch on.

:::web
[The first lesson](online.html#play-it) goes through the same thing in a minute. If you don't have a Drumboy yet, you can [play online](online.html).
:::

## first | Make a first beat

1. Open {{key:PROJECTS}}, turn {{knob:PROJECTS/ROW}} to `EMPTY SONG`, one step before the new songs, and press {{key:OK}}. Press {{key:HOME}}, then {{key:PLAY}}. There are no notes yet, so you hear nothing.
2. Tap lane key 1, the kick, and press {{key:STEPS}}. {{key:SHIFT}} + {{key:STEPS}} turns the lane keys into its steps: press 1 and 5. {{key:FACE ON}} goes to the next eight: 1 and 5 again, and the kick is on every beat.
3. {{key:SHIFT}} + lane key 3 picks the hat. Turn {{knob:STEPS/HITS}} to 7 to get seven hits, spread evenly.
4. {{key:SHIFT}} + lane key 2 picks the clap. Give it two hits, and turn {{knob:STEPS/ROTATE}} until they answer the kick.
5. To change the sound, press {{key:SOUNDS}}, turn {{knob:SOUNDS/SCROLL}}, listen, and press {{key:OK}}.
6. Pick a lane with nothing on it, press {{key:WORLD}} and turn {{knob:WORLD/LANE IN}} until you like the look of a world. It plays the lane now.
7. When you hear something good, press {{key:PRINT}}. What the lane just played becomes steps you can edit.

To start from something, load a Starter. From `NEW 1` on, every song is one: a kit, an idea and a few cards. {{knob:PROJECTS/PACK}} goes through their six packs, {{key:OK}} loads one, and {{key:PLAY}} plays it. Bare Bones, in the pack `WORKBENCH`, is the plainest: a kick, a snare and a hat.

:::web
You can also do steps 1 to 4 as a lesson, in your browser: [Make a beat](online.html#make-a-beat).
:::

## keep | Keep it

Folly saves the song you're on by itself, so it's there when you switch on again. Stop the music and wait a few seconds before you switch off, and you won't lose anything.

To save it, press {{key:SHIFT}} + {{key:OK}} on any page. `DEMO` or a new song goes into the first empty slot; one you saved before asks first. To name it, open {{key:PROJECTS}}, turn {{knob:PROJECTS/CURSOR}} and {{knob:PROJECTS/CHARACTER}} on its row, then save it again. {{ref:projects}} has the rest.

## sheet | The cheat sheet

:::web
[Print it](downloads/folly-cheat-sheet.pdf) on one sheet, both sides, or [on US Letter](downloads/folly-cheat-sheet-letter.pdf).
:::

{{sheet}}

A comma means "then". A plus means "at the same time": hold the first, press the second.

### Start here
- **Play, stop** {{key:PLAY}}, {{key:STOP}}
- **Load a song** {{key:PROJECTS}}, turn {{knob:PROJECTS/ROW}}, {{key:OK}}
- **Save it** {{key:SHIFT}} + {{key:OK}}
- **Take back, bring back** {{key:UNDO}}, {{key:SHIFT}} + {{key:UNDO}}
- **Get out of anything** {{key:HOME}}
- **See this map on the screen** tap {{key:SHIFT}}

### Make a beat
- **Turn steps on and off** hold {{key:STEPS}} + lane keys 1 to 8, {{key:FACE ON}} for the next eight
- **Change one step** hold {{key:STEPS}} + hold a lane key + turn a knob
- **Spread hits evenly** {{key:STEPS}}, turn {{knob:STEPS/HITS}}
- **Record what you tap** {{key:PLAY}}, {{key:REC}}, tap, {{key:REC}}
- **Let a world play the lane** {{key:WORLD}}, turn {{knob:WORLD/LANE IN}}
- **Keep what the lane played** {{key:PRINT}}
- **Empty the lane** {{key:CLEAR}} twice

### Notes and chords
- **Play notes** hold {{key:NOTES}} + lane keys
- **Play chords** hold {{key:HARMONY}} + lane keys 1 to 7
- **Keep both hands free** {{key:SHIFT}} + {{key:NOTES}}, {{key:HARMONY}} or {{key:STEPS}}
- **Key and scale** {{key:HARMONY}}, {{key:KNOBS}}, turn {{knob:HARMONY GROUND/KEY}} or {{knob:HARMONY GROUND/SCALE}}
- **Teach a MIDI controller** hold {{key:HARMONY}} + turn a knob, move the controller

### Shape the sound
- **Another sound** {{key:SOUNDS}}, turn {{knob:SOUNDS/SCROLL}}, {{key:OK}}
- **Ten new sounds** {{key:SHIFT}} + {{key:SOUNDS}}, {{key:FACE ON}}, {{key:OK}}
- **Make a knob move by itself** hold {{key:MOD}} + turn it
- **Add an effect** {{key:FX}}, {{key:KNOBS}}, turn {{knob:FX/EFFECT}}
- **A knob back to plain** hold {{key:CLEAR}} + turn it
- **The knob behind a knob** hold {{key:KNOBS}} + turn it, or tap {{key:KNOBS}} to stay
- **Copy, paste or remove one thing** hold {{key:COPY}}, {{key:PASTE}} or {{key:CLEAR}} + {{key:OK}}

### Play it live
- **Mute this lane, or several** {{key:MUTE}}, or hold {{key:MUTE}} + lane keys
- **Hear one lane alone** hold {{key:MUTE}} + hold a lane key
- **Mute all ten, and back** {{key:SHIFT}} + {{key:MUTE}}, {{key:MUTE}}
- **Build up, or drain** hold {{key:FILL}}, or {{key:SHIFT}} + {{key:FILL}}
- **Turn knobs that go back** hold {{key:TEMP}} + turn them, {{key:PRINT}} to keep them
- **Throw a lane into the echo** hold {{key:FX}} + a lane key, twice to leave it there
- **Play a card** hold {{key:HAND}} + a lane key

### Build a song
- **Go to a Ground** hold {{key:HOME}} + a lane key
- **Copy it into the next empty one** {{key:SHIFT}} + {{key:COPY}}, {{key:SHIFT}} + {{key:PASTE}}
- **Keep what all ten just played** {{key:SHIFT}} + {{key:PRINT}}
- **Put Grounds in order** stopped, {{key:SHIFT}} + {{key:HOME}}, hold {{key:HOME}} + lane keys
- **Play the whole song** {{key:SHIFT}} + {{key:PLAY}}
- **Export it to the card** {{key:PROJECTS}}, turn {{knob:PROJECTS/ROW}} to `EXPORT`, {{key:OK}}

## panel | The panel

{{panel}}

The ten keys under the screen are the **lanes**, one sound each. The keys on the right open **pages**. The keys on the left play, record and edit.

### Pages
- A page key opens its page, for the lane you picked, the way you left it. The same key again goes back to the page before, and {{key:HOME}} always goes home.
- If you only need a page for a moment, hold its key, turn a knob, and let go. This works with {{key:MIX}}, {{key:WORLD}}, {{key:STEPS}}, {{key:NOTES}}, {{key:EXCITE}}, {{key:BODY}} and {{key:COLOUR}}.
- {{key:FACE BACK}} and {{key:FACE ON}} move along what a page has: the Grounds on HOME, eight steps on {{key:STEPS}}, the hits on {{key:NOTES}}, the chords on {{key:HARMONY}}, the worlds on {{key:WORLD}}, the cards on {{key:HAND}}, the parts of a song, and the shelves of {{key:SOUNDS}} and {{key:PROJECTS}}. Other pages have several **faces**, one for each dot at the bottom, and they go round those.
- {{key:LANE UP}} and {{key:LANE DOWN}} change the lane, and the page stays.
- {{key:OK}} says yes to whatever is marked. It never takes you to another kind of page.

### Lane keys
- A lane key plays its lane and picks it, on every page. On {{key:MIX}} it only picks, but for its `SCOPE`, and with {{key:SHIFT}} it picks without a sound.
- **Hold** a page key and the lane keys change: steps with {{key:STEPS}}, notes with {{key:NOTES}}, chords with {{key:HARMONY}}, Grounds with {{key:HOME}}, cards with {{key:HAND}}.
- To keep both hands free, press {{key:SHIFT}} + {{key:STEPS}}, {{key:NOTES}} or {{key:HARMONY}}, and they stay so on every page until the same again, or {{key:HOME}}. The page doesn't change. The bottom line says what they are.

### Copy, paste, clear, print
- {{key:COPY}}, {{key:PASTE}}, {{key:CLEAR}} and {{key:PRINT}} work on the lane you picked, on every page. To use one on another lane, hold it and tap that lane's key.
- To use {{key:COPY}}, {{key:PASTE}} or {{key:CLEAR}} on just the one thing the page marks, hold it and press {{key:OK}}. That can be a step, a chord, an effect, a card, a part of the song or a saved song.

### Knobs
The eight knobs are the eight names on the screen. Turn slowly to go click by click, or quickly to go from end to end. A dim name does nothing right now; turn it and the screen says why.

To put a knob of a sound, an effect, the mix or a world back to its plain setting, hold {{key:CLEAR}} and turn it a little.

Most pages have more knobs **behind** these. Hold {{key:KNOBS}} to reach them, or tap it and they stay until you tap it again or open another page.

- HOME: `SWING`, `ALL RESO`, `ALL PUMP` and `WIDTH`, and the lane's `REVERB`, `RESO`, `PUMP` and `PAN`. {{key:HAND}} has the same top four, and `LANDS`.
- {{key:MOD}}: what each mover moves, and what moves it.
- {{key:MIX}}: `WIDTH` behind `PAN`, `CHOKE` behind `PUMP`, and `LOW FREQ` and `HIGH FREQ` behind `LOW` and `HIGH`. On `EQ`, the `EQ` of the whole mix.
- {{key:EXCITE}}: `TYPE`, behind the top left knob, which puts the lane on another engine. A PRISM lane has its second oscillator there, all but the `TUNE`, and a DRUM lane has more knobs for its sound.
- {{key:BODY}}: the second filter of a PRISM lane.
- {{key:COLOUR}}: the `GRIT` page of a PRISM or a sampler lane.
- {{key:STEPS}}: `ROTATE` behind `FILL`, on a lane that plays a phrase.
- {{key:WORLD}}, {{key:FX}} and the gold effects: how the world runs, which effect, which model.
- `SONG`: the changes in the slot you picked.

### SHIFT
A key on its own works on the lane you picked. Hold {{key:SHIFT}} first and it works on all ten lanes or the whole song:

- {{key:MUTE}}: **the break**. All ten lanes go quiet on the bar line. {{key:MUTE}} or {{key:UNDO}} brings them back on a later one, and {{key:MUTE}} held with a lane key brings back that lane alone. A lane you muted yourself stays muted.
- {{key:PLAY}}: the whole song, from its first slot. Alone it plays the Ground you are on.
- {{key:COPY}}: the whole Ground. {{key:PASTE}} puts it into the next empty one, never over another, and goes there. {{key:CLEAR}}, twice, empties a Ground.
- {{key:PRINT}}: what all ten lanes just played becomes a Ground of its own.
- {{key:COLOUR}}, {{key:MOD}}, {{key:FX}} and {{key:MIX}}: the same page for the **whole mix**, in gold.
- {{key:HOME}}, {{key:SOUNDS}}, {{key:HAND}} and {{key:PROJECTS}}: the pages `SONG`, `KITS`, `FINDS` and `MIDI`.

Some keys have another second job, or none. {{ref:sheet}} has them all. Or tap {{key:SHIFT}}, and the screen shows what every key does:

{{shot:shift_map|Each key's name, and its second job under it.}}

### The line at the bottom
{{shot:next_both|What plays, where you are, your ten lanes, and what comes next.}}

- **What plays**: the tempo, the Ground and the bar. `G1 2.1` is Ground 1, bar 2, beat 1.
- **Where you are**: whose knobs these are, then the page: `LANE 1 KICK · EXCITE` for one lane, in its colour, `ALL · MIX` for the whole mix, in gold. Folly's messages stand here too, dark on a pale strip.
- **Your lanes**: lit while they sound. The one you picked is in a box, and a hollow one is silent.
- **`NEXT`**: what you asked for and don't hear yet, such as `G2` for a Ground or a lane's number for a mute. A filled sign comes in, a hollow one goes out. The dashes are the beats left to the bar line, and `3 BARS` is how long this Ground still has.

### The lights
A lane key's light says what the key would do now. Hold {{key:HOME}} and they show the Grounds with something on them: a slow blink is the one you are on, a fast one comes next. Hold {{key:FX}} and they show the lanes you have thrown.

The bar on the left is the volume. The bar on the right counts the bar and shows the Energy. Its top light blinks while something waits for the bar line. With {{key:REC}} on, it starts full and empties.

# Rhythm

## home | Home

{{shot:play_sel|A lane picked, another muted.}}

Home is where you play. Each row is a lane, with its hits from left to right.

The four knobs along the top are the whole band's. The four along the bottom belong to the lane you picked and carry its number. Each one shows on the screen what it does: `ENERGY` stokes the embers, `LEVEL` lights the row, `THIN` dims the hits it rests.

{{knobs:HOME}}

- **Mute**: {{key:MUTE}} silences the lane at the next bar. Hold it and tap lane keys to silence several together, and again to bring them back. A mute stays when the next Ground comes. {{key:HAND}}'s `LANDS` makes it land sooner.
- **Copy a rhythm**: {{key:COPY}} takes the lane's rhythm, and {{key:PASTE}} puts it on another lane, or in another Ground. The sound stays. For several lanes, hold {{key:PASTE}} and tap their keys.
- **Empty a lane**: press {{key:CLEAR}} twice, because it asks first. The steps go, and so does the phrase or world that plays the lane. The sound stays. Held with a lane key it doesn't ask. {{key:UNDO}} brings it all back.

### Thin a lane
{{knob:HOME/THIN}} rests the lane's weakest hits, one more with each click: the soft ones, and those off the beat. The strongest always play.

It works on steps, phrases and worlds alike. Each Ground has its own setting, so a break can be thin and the lift full. {{key:PRINT}} keeps what you hear. A lane that follows another has no `THIN` of its own: thin the lane it follows. A sample loop in `SYNC` ({{ref:sampler}}) has no hits to rest.

### Swing
`SWING`, behind {{knob:HOME/TEMPO}}, pushes every second step late. {{key:HAND}} has it too.

### Grounds
A **Ground** is a pattern: the steps of all ten lanes, up to four worlds, and its chords. A song has {{word:grounds}}. The ten sounds belong to the song, so every Ground plays them.

- **Go to the next**: {{key:FACE BACK}} and {{key:FACE ON}}. While the music plays they skip the empty ones, and the new Ground waits for this one to end. `NEXT` counts the bars.
- **Go straight to one**: hold {{key:HOME}} and tap lane key 1 to 10, from any page.
- **Build the next Ground from this one**: {{key:SHIFT}} + {{key:COPY}}, then {{key:SHIFT}} + {{key:PASTE}}. The copy goes into the next empty Ground, and you go with it. One {{key:UNDO}} takes back both.
- **Take it to another song**: load that song and press {{key:SHIFT}} + {{key:PASTE}} there. The Ground plays on that song's sounds, and brings its own for lanes that have none.
- **Empty it**: {{key:SHIFT}} + {{key:CLEAR}}, twice. The sounds stay.

In some Starters, Ground 2 lifts the song and Ground 3 breaks it down. Go to the break, hold {{key:FILL}} for its last bar, and go back to the lift.

## step | Steps

{{shot:step1|A room for each lane, and yours is the open one. Lanterns hang higher for high notes, wider for long ones, bigger for loud ones.}}

{{key:STEPS}} shows when a lane plays.

- **Write**: hold {{key:STEPS}} and tap lane keys 1 to 8. {{key:SHIFT}} + {{key:STEPS}} keeps the keys as steps, and the same again lets them go.
- **Move**: {{key:FACE BACK}} and {{key:FACE ON}} go eight steps, half a bar.
- **Length**: {{knob:STEPS/LENGTH}} goes up to {{n:steps}} steps. Each lane has its own, and the Ground is as long as the longest.

The page follows the music until you touch a step. {{key:STEPS}} sends it back.

### Change one step
On {{key:STEPS}}, press {{key:SHIFT}} + {{key:STEPS}}, then hold a step's key, or several. The knobs now change those steps, until you press {{key:STEPS}}. On an empty step, the first turn adds a note.

{{screen:STEPS HELD|With a step held}}

A faint lantern is one that {{knob:STEPS HELD/ENERGY}} or {{knob:STEPS HELD/PLAYS}} leaves out for now. While you hold a step:

- {{key:FACE BACK}} {{key:FACE ON}} make it shorter or longer.
- {{key:LANE UP}} {{key:LANE DOWN}} move it an octave.
- {{key:COPY}} {{key:PASTE}} {{key:CLEAR}} copy, paste and remove it.

Let go and it stays picked: {{key:OK}} turns it on or off, and {{key:COPY}}, {{key:PASTE}} or {{key:CLEAR}} held with {{key:OK}} still work on it.

### Give one step its own sound
1. Hold a step and press the key of a sound page.
2. Let go and turn up to {{word:locks per step}} knobs. Only this step changes: these are its **locks**. {{key:CLEAR}} held with {{key:OK}} clears them.
3. Press {{key:STEPS}} to finish.

### Play it in
1. Press {{key:PLAY}}, then {{key:REC}}, and tap the lanes on {{key:HOME}}. Your timing is kept.
2. Press {{key:REC}} or {{key:STOP}} to end.

For just a few hits, hold {{key:REC}} instead, and add {{key:PLAY}} to stay recording. Pressed while stopped, {{key:REC}} waits for {{key:PLAY}}. A step you play over loses its `PROB`, `ENERGY` and `RATCHET`. While the whole song plays, {{key:REC}} records your performance: {{ref:song}}.

> If you can't hear your steps: Something else plays the lane, and the screen says what. {{key:PRINT}} turns it into steps. For a phrase or another lane, {{knob:STEPS/PATTERN}} on `YOUR STEPS` brings yours back. In a world they wait underneath: {{ref:worlds}}.

## notes | Notes

{{key:NOTES}} is which notes a lane plays. Hold it and the lane keys are a keyboard; {{key:SHIFT}} + {{key:NOTES}} keeps them one. Keys 1 to 8 are the song's scale, or the white keys if it has none. 9 and 10 go an octave down and up. {{key:SHIFT}} held makes a key a semitone higher. On a lane that follows the key or the chords, no note is wrong: {{ref:harmony}} explains.

{{knobs:NOTES}}

The keys only play, until you ask them to write:

- **Change a hit**: pick it with {{key:FACE BACK}} or {{key:FACE ON}}. The next key sets its note, and the knobs work on that hit until you press {{key:NOTES}}.
- **Write one note after another**: with the song stopped, press {{key:REC}}. Each key fills the next step, and {{key:OK}} takes the last one off. For a long note, hold its key and press {{key:FACE ON}}: each press adds a step, up to four bars.

### Record a melody
1. Pick a lane you can spare. Press {{key:SOUNDS}}, turn {{knob:SOUNDS/ROLE}} to `LEAD`, find a sound with {{knob:SOUNDS/SCROLL}} and press {{key:OK}}. If the shelf is empty, the lane plays samples: hold {{key:KNOBS}} and turn {{knob:SOUNDS/TYPE}} to `PRISM` first.
2. {{key:SHIFT}} + {{key:NOTES}} makes the lane keys its notes.
3. Press {{key:PLAY}}, then {{key:REC}}, and play. A note lasts as long as you hold its key. Other pages keep the keys notes; {{key:HOME}} makes them lanes.
4. Press {{key:REC}} again when you like it. {{key:UNDO}} takes the notes back.

### Chords and slides
Pick a hit with {{key:FACE ON}}, and the knobs are its own:

{{screen:NOTES HELD|With a hit picked}}

- {{knob:NOTES HELD/CHORD}} makes a chord of it, and its lanterns hang on one string. The page warns you when the lane has too few voices.
- {{knob:NOTES HELD/STRUM}} spreads that chord's notes in time.
- {{knob:NOTES SLIDE/SLIDE}} takes `STRUM`'s place on a hit with no chord. The note before bends into this one, as long as that note's {{knob:STEPS HELD/GATE}} reaches it.

With no hit picked, {{knob:NOTES/SLIDE}} is for the whole lane. With {{knob:NOTES/ARP}} on, that knob is {{knob:NOTES ARP/ARP GATE}}: at 100% the notes slide by what you had set.

On a sampler lane the first knob is `STEP` and a folder's name: it gives the hit you picked a sample of its own.

## source | Where hits come from

{{shot:steps_euclid|A lane fed by EUCLID: four hits in sixteen steps.}}

Turn {{knob:STEPS/PATTERN}} on {{key:STEPS}} to choose what plays the lane:

- `YOUR STEPS`: what you wrote.
- `EUCLID`: a number of hits, spread evenly. Switch a step on or off, and the hits as they stand become your steps.
- `PHRASE`: a ready-made pattern that fits the key, or one of your own.
- `FOLLOW LANE`: another lane's hits.

{{screen:STEPS EUCLID|With EUCLID}}
{{screen:STEPS PHRASE|With a phrase}}
{{screen:STEPS FOLLOW LANE|Following a lane}}

Nothing changes until your hand rests. Your own steps wait underneath: turn back to `YOUR STEPS`, or press {{key:UNDO}} once.

A world can play the lane too, over all of these: that is on {{key:WORLD}}. HOME says who plays the lane you picked.

### Keep what you heard
When you hear something you like, press {{key:PRINT}}. What the lane just played becomes its steps, one whole time round the Ground, so let it play through once first.

To make a phrase of your own, open {{key:STEPS}} on a lane that plays steps, hold {{key:PRINT}} and press {{key:OK}}. It becomes `MINE 1`, for any lane in this song. Find it with {{knob:STEPS PHRASE/KIND}} on the kind of lane it came from, then {{knob:STEPS PHRASE/PHRASE}}.

### Shift the whole lane
- {{knob:STEPS/LEAN}} plays it early or late. A snare a little late drags; a hat a little early pushes. The steps keep their own {{knob:STEPS HELD/NUDGE}}.
- {{knob:STEPS/RATE}} plays your steps, or the phrase, at another speed while everything else goes on: `HALF` for a half-time kick and snare, `DOUBLE` for hats. {{key:HOME}} marks the lane `/2` or `x2`. The Starter FLASH FLOOD does both, after its first Ground.
- {{knob:STEPS/LILT}} lifts some hits over others. To the right it is every third step, so the stress wanders and comes round every three bars. To the left it is the beats.

### Play a tune in two voices
A second lane can play the same tune a third or a fifth higher, always in the scale.

1. On another synth lane, set {{knob:STEPS/PATTERN}} to `FOLLOW LANE` and {{knob:STEPS FOLLOW LANE/LANE}} to the tune's lane.
2. On {{key:NOTES}}, turn {{knob:NOTES/PITCH}} to `IN KEY`. If it says `SCALE OFF`, choose a scale first: {{key:HARMONY}}, {{key:KNOBS}}, {{knob:HARMONY GROUND/SCALE}}.
3. Turn {{knob:NOTES/ROOT}} until both lanes play the same note. Then turn it up 4 semitones for a third, or 7 for a fifth.

## worlds | The worlds

A world is a generative sequencer, and a neighbour with one habit: one blinks, one weaves, one rings bells. Send a lane to a world and the world plays it. The lane's own rhythm waits underneath.

### Send a lane into a world
Pick a lane and press {{key:WORLD}}. The knobs along the top are the lane's:

- {{knob:WORLD/LANE IN}} runs along the worlds, with `NO WORLD` first. The lane goes in when your hand rests, or on the next bar line while the song plays. It comes out the same way.
- {{knob:WORLD/PART}} is what the lane does there: which firefly, which bell.
- {{knob:WORLD/STEPS}} is what its own rhythm does meanwhile. With `REST` only the world plays, `PLAY TOO` plays everything, `ON HITS` plays only where the two meet, and `IN GAPS` only where your steps are silent.
- {{knob:WORLD/RANGE}} is how far the world spreads the lane's notes.

Look around as long as you like: one {{key:UNDO}} takes the lane back to where it was.

To move several lanes, hold {{key:WORLD}} and tap their keys. Each goes into the world on show, or comes out if it was in one. They all move on one bar line, and one {{key:UNDO}} takes them all back.

A Ground has room for four worlds, each with as many lanes as you like, and {{key:FACE BACK}} and {{key:FACE ON}} go from one to the next. To hear four at once, load the Starter Market Day.

### Play it
The knobs along the bottom are the world's own, and each click is a setting you can hear:

{{screen:WORLD|Here Fireflies|Fireflies}}

A dimmed knob has only one setting for now, as {{knob:Loom/REPEAT}} has on Loom's plain weave.

Tap {{key:KNOBS}} for how the world runs. Tap it again, or {{key:OK}}, to come back.

{{screen:WORLD RUNS|How it runs|WORLD}}

With a little {{knob:WORLD RUNS/MISCHIEF}}, no two bars are quite alike.

{{worlds}}

> About Aftershock: It makes no sound without a lane to listen to. It starts on the first lane that plays; {{knob:WORLD RUNS/HEARS}} moves it to another. Each hit it hears comes back as a run of answers, and {{knob:WORLD/PART}} picks which ones your lane plays: the `FIRST`, the `SECOND`, or the `TAIL`, every one after those.

> About Switchyard: It has no hits of its own. A lane that goes in plays its own steps, in the order the trams stand. To put all the drums on at once, without waiting for the bar line, hold {{key:WORLD}} and tap them.

> The doors: On any page, press {{key:SHIFT}} + {{key:WORLD}}. While the song plays, lane keys 1 to 8 are its doors. Hold one, and its tram keeps coming until you let go; then the song is where it would have been. 9 swaps two trams, the two you hold if you hold two. 10 sends everyone home. {{key:SHIFT}} with a lane key still picks a lane.

## energy | Energy and FILL

**Energy** is how much of the rhythm you hear, from only the hits that hold the beat to all of them. {{knob:HOME/ENERGY}} sets where the Ground rests: `BREAK`, `GROUND`, `LIFT` or `PEAK`, where your steps and phrases also play harder.

- **Build up**: hold {{key:FILL}} and Energy climbs to the bar line. Let go and it goes back. Tap a lane key meanwhile to accent that lane.
- **Drain**: hold {{key:SHIFT}} + {{key:FILL}} and it drops until only the main beats are left.

It works on worlds and on your steps. A phrase keeps all its hits, except in `BREAK`, which thins it down to the beats.

## harmony | Key and chords

{{shot:harmony|The Ground's chords, tied up along a jetty. You stand at the one the knobs turn.}}

{{key:HARMONY}} has the Ground's chords, up to {{word:chord slots}} of them. Each is a boat, as long as it lasts. The lanterns on its mast are its notes, and the round lamp at its stern is its bass.

{{knobs:HARMONY/HARMONY}}

- **Walk along them**: {{key:FACE BACK}} and {{key:FACE ON}}. The knobs are the chord's own, and while the song is stopped you hear it.
- **Add one**: stop the song, go past the last chord to the `NEXT` berth, press {{key:REC}}, hold {{key:HARMONY}} and tap a lane key. Or hold {{key:COPY}} and press {{key:OK}} to take the chord you stand at, and do the same with {{key:PASTE}} to put it after another.
- **Take one away**: hold {{key:CLEAR}} and press {{key:OK}}.
- **Borrow one** from the parallel key, a sad one in major, a bright one in minor: {{key:OK}}, and again to put it back.
- **Set the key**: tap {{key:KNOBS}}, and the knobs are the whole Ground's. Tap it again for the chord's own.

{{screen:HARMONY GROUND|With KNOBS tapped|HARMONY}}

### Play the chords
Hold {{key:HARMONY}} on any page, and lane keys 1 to 7 are the chords of the key. 8 is the last one you played, again. A chord lands on the bar, or where {{key:HAND}}'s `LANDS` says, and stays until the Ground's next chord.

{{key:SHIFT}} + {{key:HARMONY}} keeps the lane keys as chords. On {{key:HARMONY}}, with the song stopped and {{key:REC}} on, each one is written where you stand, and you step on to the next.

### What a lane follows
{{knob:NOTES/PITCH}} on {{key:NOTES}} says how the lane's notes are read:

- `OWN NOTES`: as written, whatever the key.
- `IN KEY`: a note off the scale moves to the nearest one on it.
- `TO CHORD`: to the nearest note of the chord.
- `FOLLOWS KEY`: the notes move when the key or the scale changes.
- `FOLLOWS CHORD`: they move with the chords.
- `AUTO`: by the kind of sound. A bass follows the chords, a kick does not.

Your notes aren't rewritten. Turn it back and the lane plays as it did.

On a lane that a world plays, only `FOLLOWS KEY` and `FOLLOWS CHORD` make a tune; the others put every hit on one note. If a lane that follows drops most of an octave when the key moves, turn its `OCTAVE` up.

The scales are {{list:SCALE}}.

# Sound

## sounds | Choosing a sound

{{shot:browse|Turn, stop, and hear it.}}

{{key:SOUNDS}} is one long shelf: sounds on a synth lane, samples on a sampler lane.

1. Turn {{knob:SOUNDS/SCROLL}} and stop, and you hear that sound.
2. Press {{key:OK}} to keep it. Leave without {{key:OK}} and the lane has its own sound back.

A synth lane's shelf opens on sounds for its job, such as basses on a bass lane. Turn {{knob:SOUNDS/ROLE}} to `ALL` for the whole shelf. {{key:FACE BACK}} and {{key:FACE ON}} go one sound at a time, {{key:LANE UP}} and {{key:LANE DOWN}} go to another lane's shelf, and {{key:UNDO}} brings an old sound back.

On a synth lane you can also look by ear: {{knob:SOUNDS/BRIGHT}} goes to the next darker or brighter sound, {{knob:SOUNDS/LENGTH}} to the next shorter or longer one.

{{shot:browse-trial|Every sound at its place: dark to bright, short to long. The numbers are your lanes.}}

The big one is the sound you hear. An amber ring means it is only on trial.

**Nearly right?** Hold {{key:KNOBS}} and turn {{knob:SOUNDS KNOBS/VARY}}: the sound you hear drifts from home, still in tune. Back to 0 and up again goes another way. {{key:OK}} keeps it.

{{knobs:SOUNDS}}

### Kits and alternates
{{key:SHIFT}} + {{key:SOUNDS}} goes to the kits. On the shelf, turn the first knob left past `ALL` for `ALTERNATES`, then `KITS`. You don't hear these as you scroll: {{key:OK}} puts one on.

- `KITS` changes all ten sounds on the next bar, with the effects that go with them. Your rhythms stay, and a small kit leaves alone the lanes it has no sound for. `GROUP` goes from `CLUB` to `BEATS`, `POP`, `TAPE`, `HANDS`, and your own in `YOURS`.
- `ALTERNATES` offers other sounds for the same job, picked to suit the kit.

### Save your own
- **A sound**: on {{key:SOUNDS}} or any sound page, hold {{key:PRINT}} and press {{key:OK}}. Name it, and press {{key:OK}}.
- **All ten as a kit**: go to `KEEP AS KIT`, the last row of `KITS`. The second and third knobs type a name, and {{key:OK}} writes it to the card, with the effects.
- **Delete a kit of yours**: go to it, hold {{key:CLEAR}} and press {{key:OK}}, twice. {{key:UNDO}} straight after brings it back.

### Three keys for one sound
{{key:EXCITE}} is the sound source: a PRISM's oscillators, FM's ratio and depth, the sample, or the stick that strikes a bell. {{key:BODY}} is the envelope, with the filter on a PRISM or a sampler lane, and on MODAL and STRING the bar or string that rings. {{key:COLOUR}} is a filter, drive and a bitcrusher, the same on every lane.

### Play it on the lane keys
{{key:SHIFT}} + {{key:NOTES}} keeps the lane keys a keyboard on every page, so one hand plays while the other turns a knob.

- {{ref:notes}} says which key is which note. {{key:LANE UP}} and {{key:LANE DOWN}} choose the lane.
- While the song plays, the lane's own steps wait until you have let go for a bar. With {{key:REC}} on they go on, and what you play is written with them, just as you heard it. A step you play over loses its `PROB`, `ENERGY` and `CHORD`.
- {{knob:NOTES/PITCH}} still counts: on `IN KEY` and `TO CHORD` a key outside the scale or chord plays the nearest note in it. A MIDI keyboard always sounds as you press it.

**Let the notes play by themselves**: with the lane keys as a keyboard, go to one of those six pages and press {{key:PRINT}}. Now each key you tap lights a note. One is struck every half bar, two or more take turns. They follow the key or the chords as the lane does. Tap a lit key to put it out. {{key:PRINT}} again on any page, {{key:STOP}} or another lane puts them all out.

A key blinks when the semitone over it is lit. {{key:MUTE}} silences lit notes with their lane, and they are never written. To keep a phrase or a world as steps with {{key:PRINT}}, make the lane keys lanes again first.

## engines | The engines

An engine is a way of making sound. To hear what one can do, turn {{knob:SOUNDS/ENGINE}} on {{key:SOUNDS}}, and the shelf holds only its sounds.

To put your lane on another engine, hold {{key:KNOBS}} and turn {{knob:SOUNDS/TYPE}}, there or on the top left knob of {{key:EXCITE}}. The lane plays a plain sound that suits its job, for you to shape. Its notes, colour and effects stay. Step locks on the old engine's knobs go, and the screen says how many. {{key:UNDO}} brings it all back.

{{engines}}

### DRUM
Two layers, A and B. A kick is a sine that falls, plus a click. A snare is a tone plus noise. The sources are {{list:DRUM/SRC A}}.
{{engine:DRUM}}

### METAL
{{engine:METAL}}

### FM
{{engine:FM}}
Its chords are {{list:FM/CHORD}}.

### MODAL
A stick and the thing it hits. {{knob:MODAL/BOUNCE}} drops the stick and lets it fall again, as in the sound `Dropped Marble`. {{knob:MODAL/RISE}} leans it in and rubs, as in `Rubbed Skin`.
{{engine:MODAL}}
The materials are {{list:MODAL/MATERIAL}}.

### STRING
A string and a hand. Turn {{knob:STRING/WOOD}} up to sit it on a wooden box, and {{knob:STRING/BOX}} is how big the box is, from `Cigar Box` to `Attic Cello`.
{{engine:STRING}}

### BOW
A string that is kept sounding, and two pipes that are blown: `HAND` picks `BOW`, `REED` or `FLUTE`. A note lasts as long as you hold it. Turn `PRESS` and `PLACE` while it does, as a player leans in or moves along the string.
{{engine:BOW}}

### GRAIN
Up to eight tiny pieces of one sample sound at once. Start with a long `SIZE` and a high `DENSITY` for a pad, or turn both down for a stutter.
{{engine:GRAIN}}

### LIVE
Plays what comes in, as it comes in. Plug something into LINE IN and put a lane on `OPEN`: you hear it at once, through the lane's colour and effects. On `CHOPPED` you hear it only on the lane's steps, so a held chord becomes a rhythm.

Turn {{knob:LIVE/WHEN}} for what came in a moment ago: a beat, a bar, or the last sound you played. Lock it to a step, and that step answers you. Six sounds start you there: `PLUCKED` dies away, `BACKWARDS` turns the last beat round, `LAST BAR` answers a bar late, `CELLAR` is the last low sound an octave down, `BIRDCAGE` the last high one an octave up, `SWELL` fades in. To play one of your lanes in place of LINE IN, set {{knob:REC/HEARS}} on the recorder to it.

The scale on the counter is a tuner. Play one note, and it names the note and says how many cents it is flat or sharp.
{{engine:LIVE}}
{{key:STOP}} pressed while nothing plays shuts an open lane until you press {{key:PLAY}}. So does {{key:MUTE}} held with its lane key.

## prism | PRISM

{{shot:prism_osc|What you hear, drawn as it is.}}

PRISM is the one for basses, leads, chords and pads. Start from a sound you like on {{key:SOUNDS}}, then turn three knobs: {{knob:PRISM/SHAPE}}, {{knob:PRISM/TIMBRE}} and {{knob:PRISM/MORPH}}. What they do depends on {{knob:PRISM/MODEL}}: {{list:PRISM/MODEL}}.

{{engine:PRISM}}

The filters are {{list:PRISM/FTYPE}}. A wobble is a mover's job: {{ref:movers}}.

## sampler | The sampler

{{shot:smp|A sample from the card.}}

A sampler lane plays a sample from the card's `Sample` folder. Hold {{key:KNOBS}} for `FOLDER`, to change folder.

The sample tells the lane its job. A bass follows the chords; a snare, a break or your own recording does not. For a bass line you recorded, press {{key:SOUNDS}} and turn {{knob:SOUNDS/LANE ROLE}} to `BASS`.

{{engine:SAMPLER}}

### Slices
{{shot:slice|A drum loop, cut at its hits.}}

Put a loop on the lane. {{key:EXCITE}} has a page `SLICE`: turn {{knob:SAMPLER/MODE}} there to `STEP`. Folly cuts at the hits, and each step plays the slice in its own place. Move the steps to make a new beat out of the old one. `SYNC` leaves the loop whole, at the song's tempo.

{{key:OK}} opens the slices one by one, and closes them. Slices belong to the sample, so every lane that plays it shares them.

{{screen:SLICE EDIT|One slice}}

### Loops
On `SAMPLE`, turn {{knob:SAMPLER/PLAY}} to `LOOP`, and set {{knob:SAMPLER/START}} and {{knob:SAMPLER/END}} around the part to repeat. If the join clicks, turn up {{knob:SAMPLER/XFADE}}, or let {{knob:SAMPLER/AUTO}} find a better place. {{knob:SAMPLER/LOOP IN}} plays what comes before the loop once, so a real attack can lead into a note without an end.

## recording | Recording

{{shot:rec|A take under way.}}

1. Plug something into LINE IN, pick a lane, and press {{key:SHIFT}} + {{key:REC}}.
2. While the song plays, press {{key:REC}}. The take starts on the bar line and ends by itself, as long as {{knob:REC/BARS}} says. Then it loops with the song so you can hear it before you decide.
3. {{key:OK}} keeps it. {{key:CLEAR}}, pressed twice, drops it.

{{screen:REC|Recording}}

A take you keep goes to the card, in `Sample/REC`, and the lane becomes a loop, in time and as loud as you heard it. Its old steps are gone. {{key:UNDO}} brings it all back.

With the song stopped, or {{knob:REC/BARS}} on `FREE`, {{key:REC}} waits for the first sound instead, and {{key:REC}} again stops the take. Keep it and it is the lane's sample; the steps stay.

**Keep what you just played**: Folly listens from the moment you open the recorder. {{key:PRINT}} takes the last bars you played, without {{key:REC}}. {{knob:REC/BARS}} says how many of them count, and {{key:FACE BACK}} and {{key:FACE ON}} pick which. Then keep or drop it like any take.

**Three lanes from one take**: tap a beat, take it in bars, and turn {{knob:REC/MAKES}} to `3 LANES`. The low, middle and high sounds go to a lane each, with your rhythm as their steps. The page names the lanes before you press {{key:OK}}.

**Record one lane**: turn {{knob:REC/HEARS}} to that lane. Keep the take and the lane is muted.

**Record Folly itself**: turn {{knob:REC/HEARS}} to `FOLLY`. It is for that one take. Keep a take with a set number of `BARS`, and the lanes you hear in it are muted.

{{key:REC}} without {{key:SHIFT}} records your playing: {{ref:step}}.

## colour | Colour

{{shot:colour|The same eight knobs on every lane.}}

{{key:COLOUR}} is the last thing that happens to a sound before its effects: a filter, and ways to wear the sound down. On a PRISM or a sampler lane, {{key:FACE ON}} goes to `GRIT`, eight more of those.

{{knobs:COLOUR/COLOUR}}

{{key:SHIFT}} + {{key:COLOUR}} is a filter and grit for the whole mix. {{ref:fx}} says what its first knob can do.

## movers | Movers

{{shot:movers|Four movers over the lake: a sweep, a vibrato, a pan and a reverb that opens with each hit.}}

{{key:MOD}} is a lane's modulation. It has four movers: LFOs that can also follow a world, how hard you hit, or another lane. Each is drawn as a balloon: on the ice while it rests, in the air while it works.

The knobs along the top are how far each one goes, in either direction, with off in the middle:

- {{knob:MOD/TO FILTER}} opens and closes the sound once a bar.
- {{knob:MOD/TO PITCH}} gives each note a vibrato.
- {{knob:MOD/TO PAN}} drifts from side to side with the lane's world.
- {{knob:MOD/TO REVERB}} sends harder hits further away.

The knob under each is how fast, from once in eight bars to a thirty-second, and on from there in Hz. On a mover that follows something it says how: `SMOOTH` all the time, `PER HIT` or `PER BAR`.

### Make any knob move
Hold {{key:MOD}} and turn a knob that shapes a sound, on any page. A mover starts to move it, as far as you turned, and the knob itself stays where you left it. A light mark on the knob's bar shows where it sounds now.

### One mover
{{shot:movers_one|One mover on its own: the bar drawn as a line, and the light is where the song is.}}

{{key:FACE ON}} opens the mover you turned last. {{knob:MOD/TO}} is what it moves, and {{knob:MOD/SOURCE}} is what moves it.

{{knobs:MOD/ONE MOVER}}

With {{knob:MOD/START}} at `WITH SONG` all lanes stay together. At `EACH NOTE` the wave begins again with each hit, and {{knob:MOD/FADE}} brings it in slowly, as a singer's vibrato does.

{{knob:MOD/SOURCE}} goes on past the waves:

- **A world, the bar or `ENERGY`**: `GLIDE` stands where a wave has `FADE`, and is how long `SMOOTH` takes to get there.
- **`WHEEL` and `TOUCH`**: a MIDI keyboard's mod wheel, and how hard you press its keys down.
- **`LANE 1` to `LANE 10`**: that lane's hits. Each opens the sound as far as it was hit hard, and lets it fall back over `FALL`. Let the kick open a pad's `FILTER`, as in the kit `SLOW LUNGS`, or the snare throw a lead into the reverb. A muted lane moves nothing.

{{knob:MOD/TO}} reaches FILTER, PAN, LEVEL, both sends, LOW, MID, HIGH, COMP and PUMP on any sound, and PITCH on all but STRING. The lane's effects ({{ref:fx}}) are at its far end, and each engine adds knobs of its own:

{{points}}

### The whole mix
{{shot:movers_mix|The four gold ones: they move the whole mix.}}

{{key:SHIFT}} + {{key:MOD}} has four movers for the whole mix, in gold. They sweep its `FILTER`, widen it, lift its highs or send the echoes into the reverb, and a lane's hits can work them too. Hold {{key:MOD}} and turn a gold knob to start one.

A kit brings its own: try `CONCRETE ROOM`, `VELVET ROPE` and `TIDE TABLE`. `FILTER` and `RESO` move only while the mix's `MODEL` is `FILTER`.

# The mix

## mix | Mix

{{shot:mix_demo|Your lanes, on stage.}}

{{key:MIX}} is a paper theatre, and the hills on its stage are what you hear, low notes at the left and high ones at the right. The lane you picked stands in front in its own colour, the other nine far behind it.

- **One lane**: {{key:MIX}}. {{key:FACE ON}} goes on to its `SCOPE` and its `EQ`.
- **Everything**: {{key:SHIFT}} + {{key:MIX}}, and the stage turns gold. {{key:MIX}} alone brings the lane back.
- **Several lanes**: hold their lane keys and turn a knob. One {{key:UNDO}} takes them all back.
- **A closed hat cuts an open one**: hold {{key:KNOBS}}, hold both lane keys and turn {{knob:MIX KNOBS/CHOKE}} to a group. Of the lanes in one group, only the last one hit sounds.
- **Hear one alone**: hold {{key:MUTE}}, and hold the lane key too (a tap only mutes it), on any page. The same again brings the others back.

{{knobs:MIX/MIX|The lane}}
{{knobs:MIX/EQ|The lane's EQ}}
{{shot:mix_whole|SHIFT and MIX: the eight knobs are for everything.}}
{{knobs:WHOLE MIX/MIX|Everything, in gold}}

### Scope
{{shot:mix_scope|SCOPE: the last two bars as land, and the wave in front.}}

A boat crosses in two bars and leaves land behind it, high where the lane was loud: a kick is a cliff, a bell a long slope. The light on the hills is how bright the sound is, and the water in front is its wave. The knobs are the same as on `MIX`.

### When it's too loud
When loud hits push everything else away, the limiter at the output is working too hard. Turn down the gold {{knob:WHOLE MIX/MAIN}}, or the loudest lanes.

Folly plays up to {{n:voices}} synth voices and {{n:sampler voices}} sampler voices. Past that it thins the least important things first and says so.

### The gold pages
{{key:SHIFT}} with a key opens what that key does, for the whole mix. {{key:FACE ON}} goes round its pages:

- {{key:COLOUR}}: the filter.
- {{key:MOD}}: four movers ({{ref:movers}}).
- {{key:FX}}: `EFFECT A` and `EFFECT B`, the two that every lane shares.
- {{key:MIX}}: the stage, `EQ`, `COMP` and `PUMP`.

On `PUMP` and the two effects, the last knob is for the lane you picked, in its colour.

- **Choose a shared effect's model or preset**, and how loud it comes back: {{key:KNOBS}} on `EFFECT A` or `EFFECT B`. {{key:KNOBS}} again, or {{key:OK}}, when you're done.
- **Switch an effect off** while this Ground plays: {{key:OK}} on its page. Press again to bring it back.
- **Start a page afresh**: hold {{key:CLEAR}} and press {{key:OK}}. The model stays, and so does what your lanes send.

`COMP` holds the loudest moments down, so the whole mix sits closer together. `PUMP` makes room for the kick: each time it plays, the other lanes go down and come back up. Pick a lane and turn {{knob:MIX/PUMP}} to say how far, and {{knob:WHOLE MIX/PUSHED BY}} to let another lane do the pushing.

{{knobs:WHOLE MIX/FILTER}}
{{knobs:WHOLE MIX/EQ}}
{{knobs:WHOLE MIX/COMP}}
{{knobs:WHOLE MIX/PUMP}}
{{knobs:WHOLE MIX/EFFECT A}}
{{knobs:WHOLE MIX/EFFECT B}}

## fx | Effects

{{shot:fx_delay|A delay on one lane, and where it stands in the chain.}}

Every lane has {{word:lane effects}} places for effects of its own, on {{key:FX}}. All lanes share two more, in gold, on {{key:SHIFT}} + {{key:FX}}: a delay and a reverb, until you change them.

### A lane's own effects
The names at the top are the places, in the order the sound goes through them. {{key:FACE ON}} goes to the next one.

- **Choose an effect**: press {{key:KNOBS}}. {{knob:FX/EFFECT}} picks it, `EMPTY` for none, {{knob:FX/MODEL}} the kind of it, and {{knob:FX/PRESET}} a sound to start from. {{key:KNOBS}} again, or {{key:OK}}, goes back, and one {{key:UNDO}} brings back what was there.
- **How much**: {{knob:FX DELAY/WET}}. All the way up, you hear only the effect.
- **Its place in the chain**: {{key:KNOBS}}, then {{knob:FX/PLACE}}. Put a delay before a crusher and the echoes get crushed too. Put it after and the crushed sound echoes cleanly.
- **Copy it**: hold {{key:COPY}} and press {{key:OK}}, then hold {{key:PASTE}} and press {{key:OK}} on any place of any lane.
- **Back to its first preset**: hold {{key:CLEAR}} and press {{key:OK}}.
- **Off, while this Ground plays**: {{key:OK}}. Press again to bring it back.
- **On several lanes**: hold their lane keys and turn a knob. It moves on every lane that has this effect.

A place that stays dark says why. A song can only have two amps, for instance, so a third `AMP` has to wait.

A song can have up to {{word:running effects}} of these effects. When they are too much for Folly at once, one goes quiet for a while, and its page says `RESTING`.

{{knobs:FX/DELAY}}
{{knobs:FX/ROOM}}
{{knobs:FX/CHORUS}}

`CHORUS` has a third `MODEL`, `COMB`: whatever plays rings at one note, in the song's key. Turn `NOTE` while drums play and they sing.

{{knobs:FX/CRUSH}}
{{knobs:FX/AMP}}
{{knobs:FX/PHASER}}
{{knobs:FX/STUTTER}}

`STUTTER` catches the lane at the end of every bar, or of every four, and repeats the same bit. Lock its `WET` on a step to choose the moment yourself.

{{knobs:FX/RESONATOR}}
{{knobs:FX/BAD LINE}}

`BAD LINE` drops pieces of the sound, like a phone in a tunnel.

{{knobs:FX/ICE}}

`ICE` sends each hit across a frozen lake, the high notes first.

{{knobs:FX/LAMP}}

`LAMP` is a speaker that turns, like the light in a lighthouse.

{{knobs:FX/CREASE}}

`CREASE` folds the sound like paper, and every note opens the fold or closes it.

{{knobs:FX/SINGER}}

`SINGER` gives the lane a mouth, or four voices that sing its notes in the song's scale. Turn `SAY` and each note says a word.

{{knobs:FX/SHORTWAVE}}

`SHORTWAVE` makes the song's chord speak with whatever the lane plays, a voice or a drum loop. With `CHORD` on `THIS LANE` it sings that lane's notes.

### Make an effect move

- **On one step** ({{ref:step}}): turn a delay's `WET` to nothing, lock it higher on one snare, and only that snare echoes.
- **As you record the song** ({{ref:song}}): your turns are kept.
- **By itself** ({{ref:movers}}): try a slow mover on the `WET` of a `CRUSH`, or let the bar open a `PHASER`.
- **From a MIDI controller** ({{ref:midi}}).

### Throw a lane into the echo
Hold {{key:FX}} and press a lane key to send that lane into the shared delay for as long as you hold it. Tap the key again in the same hold and it stays. For the reverb, hold {{key:TEMP}} and turn the lane's {{knob:MIX/REVERB}}.

### Filter the whole mix
Press {{key:SHIFT}} + {{key:COLOUR}} and turn {{knob:WHOLE MIX/FILTER}}. In the middle it does nothing. What it does on either side is up to `MODEL`, two knobs along:

- `FILTER` closes the mix down to the left, and thins it out to the right. Turn {{knob:WHOLE MIX/KEEP LOW}} up and the kick stays while the rest goes.
- `REPEAT` loops what just played, shorter and shorter. To the left it loops in triplets.
- `TAPE`, to the left, stops the song like a hand on the reel, sooner the further you turn. To the right the pitch wobbles, like a tired cassette.

Turn it back to the middle and the song is still there, in time. If you hold {{key:TEMP}} as you turn, it goes back by itself when you let go.

### The two shared effects
{{key:SHIFT}} + {{key:FX}} opens them, and {{key:KNOBS}} picks what each one is: any of the delays and reverbs below, or `CHORUS`, two copies of the sound, one drifting to the left and one to the right. It makes a thin pad wide.

{{screen:MIX CHORUS|The shared chorus|MIX CHORUS}}

### The delays
{{models:DELAY}}

### The reverbs
{{models:REVERB}}

## perform | Playing a set

The keys for playing live.

### TEMP: turn knobs that go back
Hold {{key:TEMP}} and turn a few knobs. When you let go they all go back, on the beat. You can wreck the filter for a bar and be back on the one.

- **Keep it after all**: press {{key:PRINT}} before you let go.
- **How it goes back**: on {{key:HAND}}, `TEMP RELEASE` lets go at once or glides, and `TEMP LAND` is the line it waits for.

It works on what shapes the sound: the sound pages, {{key:MIX}}, {{key:FX}}, a world's own knobs, and on HOME `ALL FILTER`, `MAIN` and the lane's four. `TEMPO`, `SWING`, `ENERGY` and everything on {{key:STEPS}} and {{key:NOTES}} stay where you turn them.

### HAND: cards
{{shot:hand_table|Two cards on the table.}}

A card is a change you can play and take back. Hold {{key:HAND}} and each lane key has one. Press it to play the card on the next bar. Press it again to lift the card and put everything back. {{ref:cards}} lists them all.

Mutes, chords and cards wait for the bar line. If you don't want to wait, hold {{key:KNOBS}} on {{key:HAND}} and turn {{knob:HAND KNOBS/LANDS}} to `BEAT` or `16TH`. It stays so until you turn it back or switch off.

### Fill your own hand
Tap {{key:HAND}} for its page, with your {{word:hand}}:

- {{key:FACE BACK}} and {{key:FACE ON}} pick a place, and {{knob:HAND/CARD}} chooses the card that sits there.
- {{key:OK}} plays the card you picked.
- {{key:CLEAR}} held with {{key:OK}} takes it out of the hand.

{{knobs:HAND}}

### Make a card
1. Hold {{key:TEMP}} and turn knobs until it sounds right.
2. Keep holding it, press {{key:HAND}}, and then {{key:OK}}.
3. Let go of {{key:TEMP}}. The sound goes back to how it was, and your card is in the hand.

A card can carry the knobs of {{key:COLOUR}}, a lane's knobs on {{key:MIX}}, a world's own knobs and `DEPTH` on the page of `PUMP`. It keeps the {{word:card moves}} biggest moves. Where it can, it goes by the lane's job: a card made on the lowest lane moves the lowest lane of any Ground.

A song holds up to {{word:own cards}} of your own, saved with it. When the hand is full, a new one waits on {{knob:HAND/CARD}}, after all the others. To throw one away, hold {{key:CLEAR}} and press {{key:OK}} on it, twice.

To take one to another song, pick it on {{key:HAND}}, hold {{key:COPY}} and press {{key:OK}}. Load the other song, and on {{key:HAND}} there hold {{key:PASTE}} and press {{key:OK}}.

### Going back
{{key:UNDO}} takes back the last thing you did, up to {{word:undos}} back: a knob, a step, a mute, a card, a kit, a whole song you loaded. {{key:SHIFT}} + {{key:UNDO}} brings them back one by one.

If something still waits for the bar line, {{key:UNDO}} calls that off first. If it has to stop the music to change songs, it asks. It never touches a song you have saved.

# Songs and the world outside

## projects | Your songs

{{shot:project|The shelf. The demo and the new songs are at the left, your own songs are at the right.}}

{{key:PROJECTS}} is a shelf of tapes: `DEMO`, one empty song, a new song from each of the {{word:starters}} Starters, room for {{n:song slots}} of yours, and `EXPORT`. It opens on the song you loaded last.

{{knobs:PROJECTS}}

- **Jump along it**: hold {{key:KNOBS}} and turn {{knob:PROJECTS/ROW}}. It stops at `DEMO`, at `EMPTY SONG`, at your songs and at `EXPORT`.
- **Load**: {{key:OK}}. {{key:UNDO}} brings back the song you were on, with every change you had made.
- **Save**: {{key:SHIFT}} + {{key:OK}}, on the tape you stand at. On any other page it saves where the song lives. It asks before it saves over another song, or over an older version of this one, because that can't come back.
- **Keep both versions**: turn {{knob:PROJECTS/ROW}} to an empty tape and save there. The new one gets the next number in its name.
- **Copy a saved song**: hold {{key:COPY}} and press {{key:OK}} on it, then hold {{key:PASTE}} and press {{key:OK}} on an empty tape. Changes you haven't saved are not in the copy.
- **Delete one of yours**: hold {{key:CLEAR}} and press {{key:OK}}. It asks, and the same again deletes it.

### Load while the music plays
The next song comes in on the bar line, without a stop, and as loud as the old one. (Folly learns the level of your own song as it plays: give it ten seconds before you save.) If the old song is playing its last part, the new one waits for the end of it; press {{key:OK}} again and it comes on the next bar line instead. {{key:UNDO}} changes back the same way.

### Changes you haven't saved
A small red dot before the page's name, in the line at the bottom, means the song has unsaved changes. Load another song over it, and this is what stays:

- **A song from one of your tapes** keeps its changes, and its tape says `NOT SAVED`. Load it and they are there. {{key:PROJECTS}} and {{key:OK}} once more bring the version you saved, and again the changes. Saving there keeps the one you hear and drops the other, sometimes without asking. To keep both, save one on an empty tape.
- **A new song you wrote notes into** takes the first empty tape, and Folly names the slot. So does the saved version of a song whose tape already holds your changes, if you wrote notes into it.
- **Anything else is not kept**: a song where you only turned knobs, muted or swapped sounds, or any new song when no tape is empty. {{key:UNDO}} brings it back until you switch off, so save it if you want it.

## song | Grounds in a row

{{shot:deck-round|A song of eleven slots, playing the second.}}

{{key:SHIFT}} + {{key:HOME}} opens `SONG`, where your Grounds stand in order. {{key:PLAY}} here plays them from the slot you picked, and {{key:SHIFT}} + {{key:PLAY}} on any page from the first. It is a song mode: a row of slots, and each plays one Ground a number of times.

{{knobs:SONG/SONG}}

- **Write the order**: stop the music, hold {{key:HOME}} here and tap lane keys 1 to 10, one Ground after another. It writes from the slot you stand at, over the slots already there. Then press {{key:PLAY}}.
- **Pick a slot**: {{key:FACE BACK}} and {{key:FACE ON}}.
- **Add one**: {{key:OK}} puts a copy of the picked slot after it. On an empty song it starts with the Ground you were on.
- **Move or remove one**: {{key:CLEAR}}, {{key:COPY}} or {{key:PASTE}} held with {{key:OK}}. {{key:PASTE}} puts it after the slot you stand at.
- **Let Folly write the next part**: turn {{knob:SONG/NEXT PART}} to `CHORUS`, `BREAKDOWN`, `DROP` or `BRIDGE` and press {{key:OK}}. It is made from the picked Ground's own lanes, chords and phrases, in the next empty Ground, and goes after this one. For another, do the same again. {{key:UNDO}} takes the last one back. Past `BRIDGE` the knob is `STARTER`, which replaces what is on this slot's Ground with a Starter, unless that Ground is playing or comes next.
- **Another kit for a slot**: {{knob:SONG/KIT}}. Your own sounds come back at a slot that says `YOURS` and when the song stops. Knobs you turn on that kit are not kept. If the card doesn't have it, the slot plays your own sounds.
- **Lift a slot to another chord**: tap {{key:KNOBS}} and turn {{knob:SONG CHANGES/MOVE}}. At `+3 I>IV` a slot on I plays on IV: tunes, basses and chords go three steps up the scale. Drums and `OWN NOTES` lanes stay, and so does what you wrote.
- **A tempo of its own for a Ground**: turn {{knob:SONG/TEMPO}} from `SONG` to `OWN`, then set the tempo while that Ground plays. At `OVER 4 BARS` the tempo slides there from the Ground before.

### Keep what all ten just played
If the lanes just did something you want to hear again, press {{key:SHIFT}} + {{key:PRINT}}, on any page. What the Ground played its last time round, with the luck, the worlds, the fill and the cards in it, becomes steps in the next empty Ground, and you go there. One {{key:UNDO}} takes it all back.

To put the new Ground in the song, turn a slot's {{knob:SONG/GROUND}} to it. A Ground of more than four bars keeps its first four, and two hits right beside each other become one. Knobs you turned meanwhile are not in it. To keep those, record a performance.

### Record a performance
1. Put your Grounds in order, and press {{key:PLAY}} on this page, then {{key:REC}}.
2. Perform, on any page. Mutes, {{key:FILL}}, cards, chords and knob turns go into the song where they land, and so do {{key:TEMP}} moves, out and home.
3. {{key:REC}} again or {{key:STOP}} ends the take.

{{key:UNDO}} while you record takes back only the last move, and the recording goes on. After {{key:STOP}}, one {{key:UNDO}} takes the whole take out.

**What it leaves out**: what you tap on the lane keys, `TEMPO`, `SWING`, `MAIN`, the key and the choice of a sound. On a sampler lane also the sample, `AUTO` and `SEARCH` on the loop page, and `SENS` and `GRID` on the slice page.

**Your sounds stay as you made them.** Knobs the song turns go back at {{key:STOP}}. If you turn one while it plays, it stays where you put it until the next slot.

**Record from an empty song page**: press {{key:REC}}, then {{key:PLAY}}, and hold {{key:HOME}} with a lane key to choose each next Ground. Every Ground you go to becomes the next slot, for as many times as you let it go round, with your changes in it.

**Mend one change**: tap {{key:KNOBS}} on the song's page. {{knob:SONG CHANGES/CHANGE}} picks a change in the slot, {{knob:SONG CHANGES/WHEN}} moves it a step at a time, and {{key:CLEAR}} held with {{key:OK}} takes it out. A knob you recorded is one change, from its first move in the slot to its last.

### Round: let Folly deal the song
On the song's page, turn {{knob:SONG/ROUND}} to a number and press {{key:OK}}. Folly shuffles your Grounds and your cards into a whole song that grows, breaks, comes back and ends.

It takes the place of the song that was there, and {{key:UNDO}} brings that one back. Stop a recording first. The same number deals the same Round, as long as your Grounds stay as they are.

## export | Taking it with you

{{shot:project-export|The last tape on the shelf.}}

1. Load the song. On {{key:PROJECTS}}, turn {{knob:PROJECTS/ROW}} all the way right, to `EXPORT`.
2. Turn the knob `EXPORT` to what you want: a WAV of the whole mix, `STEMS` for one file a lane, or a MIDI file of the notes.
3. Press {{key:OK}}. The music stops while a WAV or stems are made, and {{key:STOP}} gives up.

{{screen:PROJECTS EXPORT|On EXPORT}}

The files land on the card in `Export`, in a folder with the song's name. A song with nothing on its `SONG` page comes out as one Ground, once through.

## finds | Things to find

{{shot:finds|A light on the shore for each thing found.}}

There are {{word:finds}} things to try on Folly, such as throwing a lane into the echo or making a card of your own. Each one you do turns on a light, and after {{key:STOP}} the screen tells you which. Nothing is locked.

{{key:SHIFT}} + {{key:HAND}} shows them all.

{{knobs:FINDS/FINDS}}

- Turn {{knob:FINDS/FIND}} and each light says its name. One you have not found gives a hint, and the page to try it on.
- {{knob:FINDS/PLACE}} goes from the shore to four places, where the things you found move. {{key:OK}} on the shore goes to the place the light is in.
- In a place, {{key:OK}} plays the thing you picked, if you have found it.

{{key:FACE ON}} goes on to `CREDITS`: a paper boat goes out for each of our thank-yous. {{knob:FINDS/THANKS}} or {{key:OK}} sends one at once.

<div id="shore"></div>

### The first evening
{{shot:evening|The first start with a new card. Somebody is on the other shore.}}

The first time you switch on with a new card, it is evening, and somebody across the water knocks three times. Knock back on the lane keys, in any rhythm you like, and wait for an answer. Any other key takes you to {{key:HOME}} and does what it always does.

It happens once. To hear it again, delete `KNOCK.TXT` from `MY FOLLY` on the card. Your lights are there too, in `FINDS.TXT`, and an update leaves them alone. Delete that file to put them all out.

<div id="show"></div>

### Let it play by itself
For a shop window, a stand, or while you make coffee: stop the music, press {{key:SHIFT}} + {{key:PROJECTS}}, then {{key:OK}} twice. The demo goes round and round.

Touch any key or knob to get your song and your page back. That first touch does nothing else.

To have it start by itself at power-on, put an empty file named `NEMSHOW.TXT` at the top of the card.

## midi | MIDI

{{shot:cables_led|CABLES: another machine's clock comes in on the left, and leads.}}

Press {{key:SHIFT}} + {{key:PROJECTS}} and go to the first of its three pages. {{key:FACE ON}} goes to the next.

- `CABLES`: how the sockets are used, the same for every song.
- `LANES`: what plays the lane on screen, on the left, and where it sends its notes, on the right. Saved with the song.
- `TAUGHT`: the controllers you have taught a knob.

A wire with nothing moving on it gets no signal. Bright runs are a clock, a small amber light is a note. The lamp burns at whoever leads: on a pole, or under the roof when Folly keeps its own time.

{{knobs:MIDI/CABLES}}
{{shot:project-midi|LANES: what comes in for each lane, and where it goes out.}}
{{knobs:MIDI/LANES}}

On `CABLES`, {{key:UNDO}} takes back your last turn, and {{key:CLEAR}} held with {{key:OK}}, twice, sets every socket as it was on the first day. Hold {{key:KNOBS}} there for `SCREEN`, how bright the screen is, and `KEY LIGHTS`, which can go to `DIM`. The instrument remembers both.

### Play Folly from a keyboard
Plug it in and play. It plays the lane on screen, whatever channel it sends on, and pads on channel 10 play the drums.

For a sequencer that plays several lanes at once, turn {{knob:MIDI/KEYS PLAY}} to `BY CHANNEL`. Lanes that share a channel, like drums on 10, each answer to one note.

### Play another instrument from Folly

1. Set {{knob:MIDI/SENDS TO}} to the other instrument's channel.
2. To hear it only there, set {{knob:MIDI/PLAYS}} to `OUT ONLY`. The lane's shutters close, on HOME too, and a keyboard at MIDI IN plays that instrument.
3. Pick its program with {{knob:MIDI/PATCH}}. If it was switched on late, turn that away and back. For a drum machine, set {{knob:MIDI/AS NOTE}} to the note that has the sound.

### Keep time with another machine
! Mind the plugs: SYNC IN takes pulses of 3.3 volts. Many small machines send 5 and modular systems send more, and that can damage Folly: put something between that brings them down to 3.3, or use MIDI. SYNC OUT sends 3.3 volts, on the tip. The MIDI sockets are small ones, type A, for a stereo plug with two black rings. A mono plug in MIDI OUT heats a part inside.

- **It leads, by MIDI**: turn {{knob:MIDI/CLOCK IN}} to `FOLLOW`, and its start, stop and continue work Folly too. {{key:PLAY}} joins a clock that is already running. With none there, Folly plays alone and leads. Whoever starts first leads, until you press {{key:STOP}}.
- **It leads, by pulses**, as a pocket machine does: check its voltage first (above), turn {{knob:MIDI/PULSES IN}} to `FOLLOW`, press {{key:PLAY}}, then start the other machine. The screen says `WAITS ON SYNC` until a pulse comes. When the machine stops and starts again, Folly begins again at step 1. If Folly runs at half or double speed, turn {{knob:MIDI/RATE IN}}: two pulses a beat suits most small machines.
- **Folly leads**: MIDI OUT sends a clock, start and stop with your notes. For a drum machine that plays its own beat, turn {{knob:MIDI/SENDS}} to `CLOCK+START`. SYNC OUT sends {{knob:MIDI/RATE OUT}} pulses to a beat while you play, or all the time with {{knob:MIDI/PULSES OUT}} at `ALWAYS`.
- **Somebody took the cable**: turn {{knob:MIDI/CLOCK IN}} or {{knob:MIDI/PULSES IN}} back to `IGNORE`, and Folly plays on alone.



{{knob:MIDI/THRU}} lets Folly sit in the middle of a chain. If a key you hold on a keyboard repeats by itself, something sends MIDI OUT back into MIDI IN, often a computer. Turn off {{knob:MIDI/THRU}}, or the computer's echo.

### A keyboard for the chords
Notes on channel 16 set the chord for the lanes whose {{knob:NOTES/PITCH}} follows the key or the chords, as long as no lane is on that channel. If your keyboard can't change its channel, hold {{key:HARMONY}} while you play. To pick another channel, or none, hold {{key:KNOBS}} on `CABLES` and turn `CHORDS ON`.

One finger is the chord built on that note, and a whole chord is read as the nearest one in the key. It starts on the next bar line and stays while you hold it. With the song stopped, each chord is written into the Ground's row ({{ref:harmony}}).

### Teach a controller a knob
Hold {{key:HARMONY}}, turn a knob on Folly, then move a knob or a pedal on your controller. From then on the controller turns that knob, in every song. To undo it, hold {{key:HARMONY}}, turn the knob again and press {{key:CLEAR}}.

{{shot:taught|TAUGHT: every controller that turns a knob, and which.}}

On `TAUGHT`, move a controller and its row comes up, or pick one with {{knob:MIDI/ROW}}. The knob beside `ROW` is the one that row turns. {{key:CLEAR}} held with {{key:OK}}, twice, forgets the row, and {{key:UNDO}} brings it back.

{{knobs:MIDI/TAUGHT}}

### Morph with a pedal
Hold {{key:TEMP}}, turn a few knobs, and let go. The song goes back to how it was. Now press a pedal that sends CC 89, and all those knobs move there together.

To use another pedal, hold {{key:HARMONY}}, press {{key:TEMP}} and move the pedal.

### Ready to use
These work on every channel, with nothing to teach. The exception is a program change. To let it load songs, hold {{key:KNOBS}} on `CABLES` and turn on `SONG CHANGE`.

{{mdtable:docs/MIDI.md}}

## card | The card

The card must be FAT32, with a Master Boot Record. A card of 32 GB or less is sold that way. One of 64 GB or more has to be formatted first, which erases it:

- **On a Mac**: open Disk Utility, choose Show All Devices in the View menu, and pick the card itself, not the name below it. Erase it with the format MS-DOS (FAT) and the scheme Master Boot Record.
- **On Windows**: right-click the card, choose Format, and pick FAT32. If FAT32 is not in the list, as with a bigger card, use a smaller one.

With a card it cannot use, Folly starts, plays the demo and says what is wrong. You can take the card out and put it back while the music plays.

### What is on it
- `FOLLY`: everything that came with Folly. An update replaces this folder, so keep nothing of your own in it.
- `MY FOLLY`: your songs, your sounds and your settings.
- `Sample`: your own samples, as WAV files in folders. Your takes go in `Sample/REC`.
- `PHRASES`: your own phrases, as short MIDI files.
- `Export`: what you export.

Folly writes only in `MY FOLLY`, `Sample/REC` and `Export`, and checks every save. Make a backup all the same.

### Your own samples
Folly lists them when it starts, and when you put the card back with nothing playing. Folders inside folders are read too. Folders of the same name show as one, and files in no folder are under `NO FOLDER`.

There is room for {{n:samples}} samples in {{n:sample folders}} folders, Folly's own among them. Folly says at the start what it left out.

### Your own phrases
Folly reads them when it starts and each time you load a song, and fits them to that song's key.

A MIDI file of chords brings its chords too. Pick it on {{key:STEPS}} to see them on the screen, and press {{key:OK}} to make them this Ground's chords.

### The first save
{{install:THE FIRST SAVE}}

## trouble | When something is wrong

If a message stays at the bottom of the screen, press any key and it goes.

If {{key:PLAY}} is on, the screen says `WAITS ON MIDI` or `WAITS ON SYNC` and nothing sounds, Folly is waiting for another machine. Press {{key:SHIFT}} + {{key:PROJECTS}}, then turn {{knob:MIDI/CLOCK IN}} and {{knob:MIDI/PULSES IN}} to `IGNORE`.

Some rows have nothing on the right, because the message already says what to do.

{{messages}}

# Look it up

## keys | Every key

{{keys}}

## cards | Starters and cards

### Starters
Each is a new song on {{key:PROJECTS}}, with its own kit and cards.
{{cards:Starter}}

### Dares
Cards that upset the song.

{{cards:Dare}}

### Moves
Cards that carry it on.

{{cards:Move}}

## credits | Credits

:::web
Folly builds on the original Drumboy Pro firmware by Randomwaves and on Nemesis by Ulf Sandfrost, and uses the work of many other people. [The credits page](credits.html) names them all, with their licences.
:::

:::paper
{{include:credits.md}}
:::
