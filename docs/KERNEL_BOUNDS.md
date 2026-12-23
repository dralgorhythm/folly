# Kernel bounds: what a first golden must sit inside

Write a new engine's or World's bounds here before its kernel, and pin its goldens only inside them. A golden outside its bounds
fails even if it is the kernel's first output: the kernel is wrong, not the bound. The tests hold the same numbers
(`tests/worlds/*Bounds.h`, `tests/engines/test_*.cpp`). If a preset sounds right and breaks a bound, change the bound in a pull request of its
own that says why. Tags: [E] an estimate, [sim] from a simulation, [M] measured. "The demo deputy" is whoever judges the sound: ask in the pull request.

Units: 24 ticks per step, 96 per beat, 384 per 4/4 bar. Renders at 44.1 kHz.

## Fireflies (S08)

Run each preset for 3 seeds × 16 bars, RATE one flash per beat, COUNT 8, Mischief 0, CYCLE on.
"Aligned" means a flash within ±8 ticks of a beat.

| Preset | Knobs | Aligned share, bars 9 to 16 | Hits per channel per bar | Other |
|---|---|---|---|---|
| Scattered | detune 40, K 0 | ≤ 40% [sim: 24%] | 3 to 5 | no two flashes on one channel closer than 12 ticks |
| Flams | detune 40, K 30 | 50% to 90% [sim: 75%] | 4 ± 1 | flams: ≥ 30% of beats carry 2+ channels within 24 ticks |
| Locked | detune 40, K 100 | ≥ 95% [sim: 100%] | exactly 4 after bar 8 | consecutive bars identical in ticks after bar 8 |
| Pendulum | K 0, DETUNE at ladder | n/a | channel i: exactly k + i flashes per CYCLE | all channels flash at tick 0 of every cycle |

Across all presets:
- **Convergence.** A jump from Scattered to Locked's K on a bar line locks within 2 bars
  [M: S08 locks in about 1]. The demo's slow pull comes from ramping K, not from a slow
  kernel: with K ramped linearly from 0 to Locked's value over 8 bars, the aligned share is
  ≥ 95% by bar 8 and its 2-bar moving average never falls by more than 5 points on the way.
- **Longest silence:** with COUNT ≥ 4, no gap over one beat on the world as a whole.
- **Repetition:** Mischief 0 with CYCLE on repeats the hit list exactly every CYCLE bars.
- **Energy:** hits at Energy e are a subset of hits at e + 1 (rank = firefly index).
- **Readings:** Tension ≥ 25% of full scale over the first bar after a jump in K, and ≤ 5%
  once locked. Spread (one turn minus the largest empty arc) ≥ 50% in Scattered and ≤ 10% in
  Locked; eight evenly spaced fireflies cap it at 87.5%, so 90% was impossible [M: S08].
- **The clock term is in** [sim]: Locked stays aligned to the transport, not to its own mean
  rate; over 64 bars the aligned share must not drift down.

## Drum engine (S10)

Each preset rendered as a single hit at velocity 127 and 64, COLOUR neutral, default tune.
Decay is the time to −60 dB from the peak. The spectral centroid is power-weighted (|X|²); magnitude weighting is pulled toward Nyquist by a decaying tone's skirts [M: S10].

| Preset | Peak at vel 127 | Spectral centroid, first 200 ms | Pitch | Decay | Shape |
|---|---|---|---|---|---|
| Kick | −6 to −0.5 dBFS | 80 to 400 Hz | settles at 40 to 70 Hz | 150 to 600 ms | peak within 5 ms; pitch sweep down |
| Snare | −8 to −0.5 dBFS | 1.5 to 5 kHz | tone layer 150 to 250 Hz | 100 to 350 ms | ≥ 15% of energy below 400 Hz and ≥ 30% above 2 kHz: both layers are heard |
| Clap | −8 to −0.5 dBFS | 1 to 3.5 kHz | none | 150 to 500 ms | 3 or 4 peaks in the first 30 ms, 5 to 15 ms apart |
| Tom | −8 to −0.5 dBFS | 100 to 600 Hz | 80 to 250 Hz | 200 to 800 ms | peak within 5 ms |

Across all presets:
- **Same every hit:** two identical triggers give identical output, within 1e-4 (phase reset).
- **Re-strike:** retrigger every 16th at 140 BPM while sounding; the largest sample-to-sample
  jump at each retrigger is at most 1.5 times the largest jump inside an undisturbed hit.
  The declick lasts 1 to 2 ms.
- **Velocity:** 64 is 4 to 10 dB below 127, and level rises monotonically with velocity.
- **Decay matches the descriptor** within ±10% (design rule).
- **Clean:** no NaN or denormal; |DC| under 1e-3 over the tail; the voice reports idle
  within 1.5 × its decay, so the pool gets it back; identical output on a second run.
- **Cost:** host ns per voice-sample recorded; the board gate is ≤ 1.2 u (not a merge gate).

## Metal engine (S11)

Drafted by the S11 stream, accepted by the demo deputy (2026-12-19). One hit per preset at velocity 127 and 64,
COLOUR neutral, centroid power-weighted over the first 100 ms.

| Preset | Peak at vel 127 | Centroid | Decay | Shape |
|---|---|---|---|---|
| Closed hat | −12 to −1 dBFS | 6 to 12 kHz | 30 to 120 ms | ≥ 70% of energy above 5 kHz |
| Open hat | −12 to −1 dBFS | 6 to 12 kHz | 300 to 900 ms | same patch as closed hat, only the decays differ; ≥ 60% of energy above 5 kHz |
| Cymbal | −12 to −1 dBFS | 4 to 10 kHz | 800 to 2500 ms | ≥ 60% of energy above 5 kHz |
| Cowbell | −10 to −1 dBFS | 0.6 to 3 kHz | 150 to 600 ms | the two strongest peaks below 2 kHz are 1.4 to 1.6 apart (808: 800/540 = 1.48) |
| Bell | −12 to −1 dBFS | 1 to 5 kHz | 600 to 2500 ms | strongest peak within 50 cents of the tuned pitch; note +12 moves it an octave |

Across all presets: the Drum rows hold as written. Two Metal extras: DECAY's listen at −1 on the open hat lands
inside the closed hat's window, and a closed hit on an open hat's lane chokes it (re-strike, declicked).

## Modal engine (N04)

Drafted by the N04 stream, ACCEPTED by the demo deputy 2026-12-20 with one addition (the roll ceiling below). One hit per preset at velocity 127 and 64,
COLOUR neutral, centroid power-weighted over the first 200 ms, "strongest" = the strongest spectral peak in the first 500 ms.

| Preset | Peak at vel 127 | Centroid | Pitch | Decay | Shape |
|---|---|---|---|---|---|
| Tom (demo lane 6) | −8 to −0.5 dBFS | 100 to 600 Hz | strongest 80 to 250 Hz | 200 to 800 ms | peak within 5 ms; pitch drops ≥ ½ semitone from the first 30 ms to 200 ms on |
| Conga | −8 to −0.5 dBFS | 150 to 1200 Hz | strongest 150 to 450 Hz | 150 to 600 ms | peak within 5 ms |
| Wood | −10 to −0.5 dBFS | 600 to 3000 Hz | | 40 to 250 ms | peak within 3 ms |
| Marimba | −10 to −0.5 dBFS | 200 to 1500 Hz | strongest within 50 cents of the tuned pitch; note +12 moves it an octave | 500 to 1500 ms | peak within 5 ms |
| Bell | −12 to −1 dBFS | 300 to 3000 Hz | | 1000 to 1900 ms | peak within 5 ms |

Across all presets: the Drum rows hold as written, except the re-strike: a Modal lane is one body, so a new hit strikes it
while it rings (design §2 rule 3) instead of declicking it. The re-strike row becomes: the jump at a retrigger stays within
1.5 × the clean hit's largest jump, the output up to the retrigger is the single hit bit for bit, and a 16-hit roll at 16ths,
140 BPM, peaks at 0.9 to 2 × a single hit and stays under −0.3 dBFS for every preset (demo addition: 2 × a hit near the −0.5 dBFS ceiling would clip). Modal extras: every listen point is per hit (design §4: moving one mid-hit changes
nothing), DECAY −1 is under 0.35 × the decay and +0.5 over 1.5 ×; POSITION to the edge and HARDNESS up each raise the
centroid ≥ 10%, HARDNESS down lowers it ≥ 10%; TUNE +1 is an octave; every preset at both ends of every listen stays under
0 dBFS and clean. Bell's 1900 ms ceiling keeps the idle check (1.5 × decay) inside the 3 s render.

## FM engine (N03)

Drafted by the N03 stream, ACCEPTED by the demo deputy 2026-12-20 as written (BELL is the Metal table's Bell row). The demo set plays no FM chords (chords are on Cathode STAB), so the chord cost row is not on the demo path. One note per preset at
velocity 127 and 64, COLOUR neutral, centroid power-weighted over the first 100 ms. A chord is one voice.

| Preset | Peak at vel 127 | Centroid | Decay | Shape |
|---|---|---|---|---|
| Bell (demo lane 9) | −12 to −1 dBFS | 1 to 5 kHz | 600 to 2500 ms | strongest peak within 50 cents of the tuned pitch; note +12 moves it an octave |
| Bass | −10 to −1 dBFS | 60 to 600 Hz | 200 to 1200 ms | strongest peak within 50 cents of the tuned pitch; note +12 moves it an octave |
| Pluck | −12 to −1 dBFS | 0.5 to 4 kHz | 150 to 800 ms | |
| Chord | −12 to −1 dBFS | 250 to 2500 Hz | 400 to 1500 ms | every chord tone is among the n + 2 strongest peaks, within 50 cents |

Across all presets: the Drum rows hold as written. FM extras: a high note with INDEX and FEEDBACK at full scale keeps ≥ 99% of its
energy within 100 cents of its carrier (the band limit, no fold-back); SUSTAIN > 0 holds a gated note and release() reaches idle within
0.75 to 1.75 × RELEASE; gate 0 rings as a one-shot; detune moves the pitch by its cents (±15). Cost: a single note ≤ 1.3 u; a four-note
chord in one voice < 2 u, and ≤ 1.3 u after the governor's first rung, with every note still sounding.

## String engine (N05)

Drafted by the N05 stream 2026-12-20, for the demo deputy to accept (not on the demo path). One hit per preset at velocity 127 and 64,
COLOUR neutral, centroid power-weighted over the first 200 ms. "Fundamental" = the lowest spectral peak within 20 dB of the strongest, first 500 ms.

| Preset | Peak at vel 127 | Centroid | Decay | Shape |
|---|---|---|---|---|
| Pluck | −10 to −1 dBFS | 300 to 2500 Hz | 1000 to 2500 ms | peak within 3 ms |
| Bass | −10 to −1 dBFS | 80 to 800 Hz | 700 to 2000 ms | peak within 5 ms |
| Pipe | −10 to −1 dBFS | 250 to 2000 Hz | 250 to 700 ms | peak within 5 ms; every even harmonic (2, 4, 6) ≥ 20 dB under its odd neighbours |
| Mute | −12 to −1 dBFS | 200 to 1500 Hz | 120 to 380 ms | peak within 5 ms |

Across all presets: the Drum rows hold as written, except the re-strike, which is Modal's (one object per lane: a hit plucks the ringing
string; jump within 1.5 × the clean hit's, output up to the retrigger bit for bit, a 16-hit roll at 16ths, 140 BPM, peaks at 0.9 to 2 × a
single hit and under −0.3 dBFS). String extras: every preset's fundamental within 50 cents of TUNE and note +12 an octave; tuning within
10 cents from TUNE 240 to 1050 (the fractional delay); TUBE 0 to 1000 moves no pitch (fundamental within 50 cents); an 8-note melody on
one lane (every hit a new pitch onto the ringing string) stays under −0.3 dBFS with every retrigger jump within 1.5 × the largest clean
hit's; listens as Modal's (DECAY −1 under 0.35 ×, +0.5 over 1.5 ×; POSITION to the bridge and HARDNESS up raise the centroid ≥ 10%, HARDNESS
down lowers it ≥ 10%; TUNE +1 an octave; per hit; every preset at both ends of every listen clean and under 0 dBFS). Cost: ≤ 2.2 u.

## Grain engine (N06)

Drafted by the N06 stream 2026-12-21, for the demo deputy to accept (not on the demo path). One hit per preset at velocity 127, COLOUR
neutral, on the built-in samples, centroid power-weighted over the first 200 ms.

| Preset | Peak at vel 127 | Centroid | Decay |
|---|---|---|---|
| Frost (Crash) | −24 to −1 dBFS | 3000 to 14000 Hz | 1800 to 3000 ms |
| Haze (Bass Stab) | −20 to −1 dBFS | 100 to 1500 Hz | 1300 to 2300 ms |
| Stutter (Conga) | −14 to −1 dBFS | 200 to 1000 Hz | 200 to 400 ms |
| Gravel (Hat Open) | −24 to −1 dBFS | 1500 to 10000 Hz | 450 to 900 ms |

Across all presets: decay within 10% of the descriptor's; the same hit renders the same samples; any segment split renders the same
samples. Grain extras: a grain plays at the note's pitch and from POSITION's place; any settings, notes and listens stay clean, never
read outside the sample and fall idle after release; a missing or unloaded sample is silent, not a fault. Cost: ≤ 2.9 u at the
densest cloud (eight grains).

## PRISM engine (N-C1, N-C2)

Drafted by the PRISM stream 2026-12-21, for the demo deputy to accept (off the launch path, not on the demo path). One hit per preset at
velocity 127, note 60, COLOUR neutral, centroid power-weighted over the first 100 ms (`tests/engines/test_prism.cpp` holds the same table).

| Preset | Model | Peak at vel 127 | Centroid | Decay |
|---|---|---|---|---|
| SAW BASS | VA | −12 to −1 dBFS | 80 to 900 Hz | 300 to 700 ms |
| PWM PAD | PWM | −14 to −1 dBFS | 300 to 2500 Hz | 1400 to 2800 ms |
| HYPER | SUPERSAW | −12 to −1 dBFS | 500 to 5000 Hz | 450 to 900 ms |
| GLASS | WAVETABLE | −12 to −1 dBFS | 600 to 5000 Hz | 250 to 600 ms |
| FOLD PLUCK | FOLD | −12 to −1 dBFS | 300 to 4000 Hz | 400 to 900 ms |
| CHIP ARP | CHIP | −12 to −1 dBFS | 400 to 6000 Hz | 450 to 1000 ms |
| DRAWBAR | ADDITIVE | −12 to −1 dBFS | 200 to 4000 Hz | 600 to 1300 ms |
| CHOIR | FORMANT | −16 to −1 dBFS | 200 to 3000 Hz | 1300 to 2400 ms |

Across all presets: the Drum rows hold (decay within 10% of the descriptor's tail, DC under 1e-3, declick, segment-size bit-exactness).
PRISM extras: every model's strongest peak within 25 cents of TUNE (FORMANT: of the nearest harmonic of TUNE) at notes 48/60/72 and detune +50 within 15 cents; band-limited at MIDI 96
(≥ 0.97 of the energy on harmonics for every model's brightest setting, ≥ 0.99 for plain saws and pulses); every model at both ends of SHAPE,
TIMBRE and MORPH with RESO, DRIVE, SUB and NOISE up stays clean and under 0 dBFS; the named macro moves brighten (centroid ≥ 1.15×); every
listen at both ends clean, and TIMBRE/MORPH/CUTOFF moving together never steps over 0.6. Cost: ≤ 1.9 u per preset (`cost()` an upper bound).

## Aftershock (S09)

Written by the S09 stream from audit 03 (canonical copy: `tests/worlds/AftershockBounds.h`, PR #218), confirmed by
the demo deputy 2026-12-19 with three additions:

- **Mischief never outshouts the shock:** at any Mischief, no echo is louder than its shock, and a roll has at most
  twice its Mischief-0 hit count. (W79: a flare jumps at least a third of the way to its shock, and drags its next flight by up to an eighth.)
- **Every roll ends:** at Mischief 0, every roll is silent within 4 bars of its shock, every preset, extreme DRIFT.
- **Dense input stays tidy:** with a shock on every 16th, host drops 0, 3 to 64 hits a bar, no channel under the
  6-tick gap.

## Sandpile (W04), written ahead of the stream

Demo deputy, 2026-12-19, from audit 03 §3.8 and the demo set (PERC on channel 0 trickles, TOM on the avalanche
channels lands at phrase ends, STAB's cutoff listens to Tension). 8 × 8, HOLD every 4 bars, 3 seeds × 64 bars
(16 phrases), Mischief 0 unless stated.

- **Fills end on the one.** With HOLD on, every avalanche wave falls inside the last beat of its phrase, and the
  last wave lands at or before the next downbeat. A large avalanche (115 cells from the centre) must not spill
  into the next bar. No wave sounds on or after the downbeat (design: waves past it are not sounded and the pile
  settles silently; starting the release earlier is also allowed). Not clipped: the last sounded wave of a capped
  avalanche is at most half the velocity of its loudest wave, so it decays rather than cuts. This is FILL's rule
  (feel test 4) applied to a world.
- **Nothing between releases except the trickle.** Avalanche channels are silent outside the release window.
  The trickle channel (a grain landing; its own channel; rank 0, which survives thinning, so SHIFT + FILL drains
  to the drip, not to silence) gives 2 to 8 hits a bar at default POUR. With HOLD 0, trickle and waves interleave.
- **"Will it fill, and how big?"** Across the 16 phrases: release sizes vary (coefficient of variation ≥ 0.3),
  at least 1 in 4 releases is at least twice the median, and at most 1 in 8 is empty.
- **Tension loads and lets go.** Rescaled Tension never falls inside a held phrase, rises by at least 30% of full
  scale across it, and drops by at least 40% of full scale on a release at least twice the median.
- **Contract rules:** Energy subset (rank = wave number; Energy never changes POUR, design §3); no channel under the 6-tick gap; velocity ≤ 127; state
  ≤ 128 B; CYCLE with Mischief 0 loops exactly; Mischief changes the drop site and how hard
  a thrown grain lands, never when, and no grain is louder than 96 (W79: a site alone could not be
  heard in Landslide).
- **Demo content (mine, not the kernel's):** the demo's seed is chosen so the phrase ending bar 64 has the
  largest release in the set.

## Tombola (W07), written by the stream before the kernel

No demo set uses Tombola (T2), so the W07 stream wrote these from audit 03 §3.1 and design L19; the demo deputy owns them from here.
Canonical numbers: `tests/worlds/TombolaBounds.h`. Design: the hexagon is fixed and gravity turns in clicks on the grid (L19), so a
low BOUNCE settles between clicks and every click replays the same tumble (a near-loop with no CYCLE); a high BOUNCE never settles
(the audit's scatter). 3 seeds x 16 bars, Mischief 0, CYCLE off; bars 0-1 are the first fall and are skipped.

| Preset | Knobs (SPIN GRAVITY BOUNCE BALLS) | Hits a bar | Other | Measured [M] |
|---|---|---|---|---|
| Tumble | 72 64 48 48 (a wall a bar, 4 beads) | 3 to 10 | steady: busiest bar minus quietest <= 3; every bar's loudest >= 80 | 5..5, loudest >= 87 |
| Cartwheel | 88 72 40 48 (a wall a half bar) | 6 to 16 | steady, as above | 10..10, >= 98 |
| Drift | 120 64 60 64 (a click a step, 5 beads) | 6 to 20 | steady, as above | 11..13, >= 87 |
| Rattle | 88 64 100 24 (3 lively beads) | 6 to 32 | scatter: <= 25% of bar pairs share a 16th pattern | 16..25, 0% |

Across all: BOUNCE 127 gives more hits and fewer repeating bars than BOUNCE 0 (Tumble's other knobs); SPIN still is silent after
bar 3 and a heard hit sounds within a beat; CYCLE 1/2/4 loops exactly at Mischief 0 and Mischief 64 varies the passes; >= 2 ranks
per preset, Energy subset; seeds differ in density by <= 20%; 6-tick channel gap, nothing dropped; the WORLD scene moves <= 48 tiles
(32 x 20) a frame at 120 BPM / 30 fps [M: 34].

## Loom (W06, PR 457), Traffic (W08, PR 459), Ringing (W03, PR 460), Constellation (W05, PR 461): reviewed 2026-12-21

All four streams wrote their bounds before their kernels (the canonical copies are `tests/worlds/<World>Bounds.h` on each PR),
because nothing was here first. The demo deputy reviewed them on 2026-12-21. **All four are accepted as written, plus the
additions below.** An addition is a bound the stream adds to its header in the same PR. Like every bound here, it can't be
widened in the PR: a preset that breaks one goes to the demo deputy. Each world also checks its pole (design §16): Loom
(Dust) needs one preset whose loop period doesn't divide 16, which Herringbone, Satin and Homespun already meet. Traffic
(Glitch) needs Rush Hour's 30% of hits off the grid, which it has. Ringing (Haunt/Dust) needs TENSION's arc from rounds and
back, which it has. Constellation (Haunt) needs two odd-metre presets, which it has.

**Every world (applies to all four, and to any world after them).** Energy subset: hits at rank ≤ r are a subset of hits at
rank ≤ r + 1, ticks and channels exact. Three named readings, each moving at least 15% of full scale over one cycle or 8
bars (whichever is shorter) in at least one preset; a reading the world marks flat is exempt. A dead reading makes a dead
the movers, and the demo leans on listens (feel test 10).

- **Loom.** Mischief (W79): at 127 at most 1 in 8 warp-picks change; an added hit is at rank 1 and velocity 64 or less, so GROUND
  hears it and BREAK stays clean; no crossing on a beat goes missing. (1) Readings: in Herringbone, TENSION (the longest float) spans at least 25% of full scale over one period, and
  PHASE rises monotonically through each repeat and falls once at its end. Tabby may mark TENSION flat. (2) Accent
  hierarchy: the rank-0 crossings' mean velocity is at least 16 above the mean of ranks 2 and up, so the comb is heard and
  SHIFT + FILL thins to the beat of the weave rather than to a smear. (3) The strum: within one pick, the hits are spread
  over at most kFlight ticks and in channel order. Their order turns every pick, which is already stated; pin it as a
  check.
- **Traffic.** (1) A free-flowing preset at Mischief 0 has TENSION exactly 0 (no car stopped), so a listen on it is silent
  until the road jams. (2) SPREAD (the headway variance) at kJamMischief moves at least 15% of full scale within any 8 bars
  of Rush Hour. (3) Velocity carries speed, so no fast car's pass may be quieter than a crawling car's. Mean velocity at
  LIMIT 5 is at least 12 above the mean at LIMIT 1, with the other knobs fixed.
- **Ringing.** (1) Place taps (the musical mode for tuned percussion): a lane on a place sounds exactly once a row at a
  fixed offset in the row, and its value is the bell number (0..BELLS−1). Every bell appears at each place over a plain
  course of any method except Plain Hunt's fixed-treble cases. (2) Rounds is an event: the row that returns to rounds
  reads TENSION 0 and PHASE 0 on that same tick. (3) Hit cap: kGrooveHitsMax 24 applies only at RATE faster than a 16th.
  At a 16th, the most is 16 a bar.
- **Constellation.** (1) At the lowest Energy (rank 0 only), every preset sounds at least once every 2 bars. The cycle
  rule alone allows a faint stretch of sky that goes dark for most of a long cycle. (2) Accent hierarchy: velocity is
  monotone in brightness (a brighter star never quieter). (3) At most one shooting star (Mischief) a bar. It crosses
  the eight channels in order, one hit each, at least kMinHitGap apart and never two on one tick; every hit is rank 1 and quieter than any
  star, so never the loudest of its bar. It is a surprise, not a new downbeat. (Until 2026-12-22 it was one hit at rank 3 on one channel, which
  no lane heard below PEAK.)
Every-world bounds checked [M]: Energy subset exact (rank is a function of velocity); readings over 8 bars: TENSION 51% (Rattle), PHASE 97% (Drift), SPREAD 32% (Rattle).

## Owls (#1485), from the design thread's rules and measured table, 2026-12-23

Canonical copy: `tests/worlds/OwlsBounds.h`. The bar is Jordan's: each knob is heard and seen.

- **Every stop is heard.** With a new slot's two owls awake, a stop of TURN changes at least 67% of the owls' hits, WAIT 82%, MANNERS 91%, AWAKE 20%, on each
  of five kinds of lane (a kick, a snare, a five-step loop, a tune, one phrase); on hats that fill every 16th, 60, 28, 100 and 17%. Changed: another moment,
  another owl, or an eighth louder or softer.
- **Every stop is seen** on a stopped page: at least 4000, 1500, 2000 and 500 of its 57,600 art pixels with four awake (MANNERS 1000 with two).
- **No owl that is awake is ever silent**, in any of the 192 settings on any of the six lanes.
- **Your turn is yours.** With a turn's rest after theirs, no owl sings over you, at any TURN; FAIR and POLITE never land on top of a hit of yours.
- At most 48 hits a bar (hats on every 16th, ROWDY, MISCHIEF full), and never quiet for longer than four bars while the lane plays.
