# Memory ledger

What each memory region, screen and kernel of the board firmware may spend, checked on every pull request in CI's ARM job and host tests (`tools/arm_check.py` here).
**Loosening a number (a larger growth, a smaller floor, a higher budget or ceiling, a row removed) needs its reason in the pull request.**

## Rules

For each region (`tools/mem_ratchet.py`), `delta` is the used bytes minus the base's, and `free` is region size minus used.

1. **Growth.** `delta` may not exceed the region's growth per PR.
2. **Floor, once met, holds.** If the base has at least `floor` bytes free, the PR must too.
3. **Floor not yet met is a ratchet.** If the base has less than `floor` free, `delta <= 0`.
4. **ITCM has no free-bytes floor.** What it holds must fit `gen_itcm.py`'s default `--budget`; `tools/board_cost.py --itcm` picks the functions. `tools/itcm_cover.py` fails when a function in that list is
   not at an ITCM address: a renamed one would leave with every count unchanged.

Samples' room, at least: 5205 KB

The samples and the recordings get the SDRAM that is left when all else has its own (`Card::allocate`). `tools/sample_room.py` runs the start-up in an
emulated core and fails under the line above; `--spends` says who took what. 1 MB is 12 s of mono recording, and three of the heaviest kits may be wanted
at once (4.3 MB: the one that plays, the next slot's, the waiting song's).

## Regions

<!-- tools/mem_ratchet.py reads this table: region, floor (free bytes, or -), growth per PR (bytes). -->
| Region | Floor (free bytes) | Growth per PR (bytes) | Why |
|---|---:|---:|---|
| FLASH | 20480 | 8192 | Keeps a card build linking: `DBOY_BOARD_SESSION` with `DBOY_SEQ_CYCLES` needs 13.6 KB more than a player's build (counted 2026-12-26), and the rest is for a card's new runs (`tools/staged_build.sh` fails under 1 KB). Within 10 KB of the floor, a PR that adds flash trims the same, unless the integrator signs off. |
| RAM_D1 | 8192 | 30720 | Above the floor lies code of the sound's (`platform/d1_code.ld`), which flash then holds packed, at about half. When something needs the room more, take a file out of that list (what only the start runs is out already: `DBOY_ONCE`, `core/Cold.h`); RAM_D3's row says what that costs the samples. `app::Sequencer` (13 KB) and PLATE's short lines (32 KB, `fx/FxPlate.h`) are here because the interrupt waits less for them than in SDRAM. So are the tables that name each knob, engine, effect and World (`.tables`, 20 KB), which flash holds packed. What pages remember between pictures (27 KB) lies in SDRAM instead (`.sdram_bss`): at most 0.1 ms a picture (modelled, 47 pages), and so do the notes of the card's and the log's code and the card's open files (9 KB) and what the screen's tiles showed (3 KB), which only the main loop reads. CHORUS's memory (16 KB) lies in SDRAM too: it is read and written in a row, a few lines of the cache a block. So does the picture's list (48 KB, `main.cpp`): 0.16 ms (modelled, 65 pages) |
| DTCMRAM | 8192 | 4096 | `audio::EngineLanes` (21 KB, the patches every sounding voice reads), `fx::lane::LaneRack` (11.6 KB, what the lanes' effects remember), `app::Transport` (3 KB) and the 16 KB stack |
| RAM_D2 | - | - | PRISM's, FM's and SPRING's code (`platform/d2_code.ld`): what they grow by must fit in what is left. In a build with `DBOY_DEBUG_HOOK` the debug mailbox (19.3 KB) instead |
| RAM_D3 | - | - | its first 2 KB are not cached, for transfers. The rest: the code of COLOUR, TAPE and three Worlds (13.8 of 14 KB, `platform/d3_code.ld`). What is copied on stands 3.1 KB over a step of 16 KB, so taking more than that out of ITCM and RAM_D1 to D3 costs the samples 16 KB, and `tools/sample_room.py` fails |
| ITCMRAM | - | - | gate: used bytes fit `gen_itcm.py --budget` (rule 4) |

What takes SDRAM, each once at start-up (the heap never frees and is sealed after it, `memory/SdramHeap.h`); the samples' room gates the sum:

- PRISM's card banks (`audio::WaveBanks`): 24 slots of 32 KB, 795 KB with the directory, only when the card has `/FOLLY/PACKS/PRISM/BANKS.NPK`.
- The song that waits for its bar line, then the one that left (`app/SongSwap.h`): one `Project`, 167 KB.
- The lines of the lanes' own effects (`cap::kLaneFxRunning` of `cap::kFxLineBytes`): 12 x 128 KB, whether or not a song uses them.
- What the sound pages read (`fx/lane/LaneScope.h`): 45 KB.
- The lines of the mix's REVERB (`fx/FxReverb.h`): 256 KB, as PLATE needs. HALL (205 KB) and SPRING (97 KB) have theirs in the same room, since one engine runs at a time and a change silences the room first.
- The sequencer's events past the first 50 (`cap::kEventsNear`, `app/EventQueue.h`): 19 KB, which only a burst reaches.
- What the card's check, the MIDI export and FILES' rows work in (`app/Workroom.h`): 384 KB. A search for slices and the export too: 32 KB.
- What FX and SOUNDS keep of the steps' locks they pass (`app/HeldLocks.h`): 64 KB, as many as sixteen full Grounds hold.
- What is unpacked at start-up (`memory/Packed.h`), at the end of the SDRAM: `PACKED_BYTES` in `firmware/CMakeLists.txt`.

## Screens

The bus cost of the worst frame of each view **while playing**, in tiles (32 x 20 px). A frame costs its pixels sent plus 24 for each window's set-up, over 664,
so a whole tile counts 1. Counted by the board's own presenter on the host's fake bus (`tests/app/test_screen_budget.cpp`): two bars at 30 frames a second, without the frame of a key press.
Aim for about 60 tiles while playing and no idle animation. When a change beats a row, lower it: the test prints the number.

<!-- tests/app/test_screen_budget.cpp reads this table: view, budget (the worst frame's bus cost, in tiles). -->
| View | Budget (tiles) | What moves |
|---|---:|---|
| PLAY playhead | 92 | every lane's swatch and hits, the pill's marks and the BAR capsule |
| HOME ALL FILTER | 109 | the demo, ALL FILTER turning: its band lies over every row |
| HOME DELAY | 70 | the demo, DELAY turning on a lane of many hits |
| HOME lanes | 229 | four lanes in and out of a World, once a bar |
| WORLD list | 168 | the list of Worlds under a turning hand |
| PLAY worlds | 59 | the demo with every lane on |
| PLAY TEMP | 91 | the demo, TEMP held and let go: the ferns of ice |
| NEXT lanes | 132 | three lanes muted and asked back once a bar; the worst is the bar line |
| NEXT ground | 44 | a Ground queued on the demo, and landing |
| HOUSE new song | 50 | STEPS: the lantern's light and the playhead |
| HOUSE demo | 42 | the same on the demo, the next bar coming in |
| HOUSE full | 58 | every lane plays all 64 steps, with chords |
| HOUSE stairs | 52 | the same with an arpeggio of three octaves and SLIDE |
| HOUSE short | 51 | the same on a lane of eleven steps |
| HOUSE slices | 46 | a sample on SYNC with hits of its own over it |
| HOUSE notes | 50 | NOTES: the room under a keyboard |
| HOUSE phrase | 62 | a lane that a phrase plays, with ratchets |
| HOUSE lanes | 299 | a hand going from lane to lane, two a second |
| FILTER turn | 233 | PRISM's FILTER, CUTOFF turning: every ray is drawn again |
| MIX pump | 11 | nine lanes ducked by the kick |
| COLOUR hits | 153 | every hit rolls through the surface |
| MIX theatre | 185 | ten lanes struck twice a second, DELAY and REVERB at half |
| MIX scope | 100 | SCOPE: the last two bars as land, the wave across the water |
| MIX filter | 147 | the mix's FILTER while its knob turns |
| MIX eq | 158 | EQ, all lanes struck twice a second while its knobs turn |
| MIX comp | 84 | COMP, every lane struck twice a second |
| MIX pump page | 184 | PUMP: nine sunflowers bow twice a second |
| MIX delay | 211 | DELAY's lake with FEEDBACK near its end |
| MIX reverb | 161 | REVERB's fjord |
| FX delay | 92 | a lane's DELAY |
| FX room | 183 | ROOM; a glide between presets takes up to 270 for five pictures |
| FX chorus | 88 | CHORUS |
| FX crush | 96 | CRUSH |
| FX phaser | 155 | PHASER on its sweep |
| FX stutter | 160 | STUTTER |
| FX resonator | 186 | RESONATOR |
| FX bad line | 263 | BAD LINE: snow over the whole picture |
| FX bad line, TEMP | 246 | the same, TEMP held and let go |
| FX ice | 129 | ICE |
| FX lamp | 210 | LAMP turning once a second |
| FX crease | 195 | CREASE folding with every hit |
| FX singer | 183 | SINGER |
| FX shortwave | 74 | a new vowel with each hit |
| FX voice tune | 221 | a voice and one on each side, two words a second; the worst is the hill going elsewhere |
| FX comb | 49 | CHORUS on COMB |
| FX amp | 124 | AMP |
| FX empty | 69 | an empty place: the lane's own sound, struck twice a second |
| PRISM osc | 79 | the lights and the fox while a note sounds |
| PRISM osc 2 | 75 | the wave swells with each note and melts into the next |
| PRISM voice | 30 | the strings swing while the note is loud |
| PRISM filter | 177 | the lights move with the curve while the envelope falls |
| PRISM amp | 8 | a bead on the envelope |
| PRISM filter 2 | 198 | two curves move while the envelope falls |
| PRISM grit | 77 | as PRISM osc 2 |
| DRUM excite | 114 | the rain garden: drops, rings and frogs |
| DRUM body | 114 | as DRUM excite |
| DRUM more | 75 | the two layers' waves swell with each hit |
| MODAL body | 132 | the pond: six rings and the trout |
| FM excite | 57 | the tank: jellyfish, fish and cats |
| METAL body | 149 | the porch: chimes, lanterns and mist |
| GRAIN cloud | 61 | the field: rain, gusts and crows |
| BOW hand | 121 | the window next door: she bows with every note |
| BOW bright | 310 | the same while a hand turns BRIGHT |
| STRING body | 78 | the washing line while DECAY rings |
| WORLD fireflies | 33 | the clusters' glows and flashes over a still backdrop |
| WORLD sandpile | 115 | the hopper, the rope and the waves; the release drops it all |
| SAMPLER sample | 91 | a light where the sample reads, Fern, the surf |
| SAMPLER loop | 61 | the wave swells, and a light goes round the loop |
| SAMPLER slice | 95 | the pieces bob, and the one that plays lights up |
| SAMPLER filter | 171 | the curve is a wave as wide as the page |
| SONG roll | 46 | the sheet being played, turning a bar |
| SOUNDS trial | 28 | the sound on trial: its ring and its record |
| SOUNDS turn | 125 | a hand on BRIGHT and LENGTH, four clicks a second |
| MOD movers | 201 | four balloons at work over their whole reach |
| MOD one mover | 62 | the mover opened: its balloon and its bar |
| MOD mix movers | 244 | four movers of the mix |
| HARMONY keys | 64 | the firefly on the deck; the worst is a change of chord |
| WORLD ringing | 32 | the row's mark, the struck bell and the postie |
| WORLD loom | 157 | the shuttle over a still warp; the worst winds the cloth down |
| WORLD aftershock | 53 | four balls bounce along the chalkboard |
| WORLD constellation | 44 | the line over a fixed sky, and the stars it crosses |
| WORLD tombola | 42 | the beads, the arrow and the struck wall |
| WORLD traffic | 91 | fourteen cars glide, each with a smear behind it |
| WORLD owls | 79 | the owls sing in turn; the worst is a turn changing hands |
| WORLD pawnshop | 89 | two bars bought, four of interest; the worst is the bar line, when a thing goes on each shelf |
| WORLD owls wait | 95 | the same while a hand turns WAIT |
| WORLD switchyard | 139 | the trams roll out; the worst is the bar line |
| LIVE excite | 74 | the bag goes along the cake, the knife through its slice; the worst is the bar line |
| LIVE tunes | 73 | a held note: the scale's needle, its face and its words, while the bag goes along |
| REC line | 117 | the same, and the bar goes to the window |

## Kernels

Instructions per audio block (`I2S_BLOCK_SIZE` frames) per kernel on the Cortex-M7 as QEMU runs it
(`tools/qemu_kernels.py`: mps2-an500, `-icount`, the firmware's own objects and flags). They repeat exactly. They are not cycles.

- **Fails:** a change whose own step makes a kernel more than 3% dearer and leaves it more than 3% over its row; the change that takes one past 10% over its row; a kernel, engine or World with no row; a row no kernel measures.
- **Warns:** a cheaper kernel, and small steps that add up. Leave rows your change did not move alone: two changes that each move a total a little then never conflict here.
- `tools/arm_check.py --seed` writes the rows with the compiler below. Another counts a few percent differently.

Toolchain: `arm-none-eabi-gcc (15:14.2.rel1-1) 14.2.1 20241119`

<!-- tools/qemu_kernels.py reads the Toolchain line above and this table: kernel, instructions per block. -->
| Kernel | Instructions per block | What runs |
|---|---:|---|
| fx.reverb | 4767 | PLATE, SIZE 0.7, 2.5 s, from a mono bus |
| fx.reverb.size | 6215 | the same, SIZE turning without a pause |
| fx.duck | 765 | one ducked fader, a start in every block |
| fx.pump | 1756 | PUMP with FOLLOW up, and one ducked fader |
| fx.punch | 2265 | PUNCH: its filter in stereo, half way down |
| fx.punch.rec | 1010 | PUNCH holding REPEAT at the centre: it records the mix |
| fx.punch.repeat | 1493 | REPEAT looping a sixteenth |
| fx.punch.stop | 3643 | TAPE stopping over a half note |
| fx.punch.wobble | 3636 | TAPE wobbling, the knob at its end |
| fx.limit | 697 | the master limiter on a mix under its knee |
| fx.limit.work | 2059 | the same turning a loud mix down |
| fx.delay | 2944 | DELAY, 375 ms, feedback 0.45 |
| fx.chorus | 2681 | CHORUS |
| fx.tone | 1091 | the mix's LOW, MID and HIGH off their 0 |
| fx.lane.none | 280 | the bench itself, and a chain with nothing in it |
| fx.lane.delay | 2993 | DELAY, DIGITAL, an eighth dotted, WET at a half |
| fx.lane.delay.tape | 3279 | the same on TAPE |
| fx.lane.delay.lores | 3476 | the same on LORES |
| fx.lane.room | 4122 | ROOM, at half the rate |
| fx.lane.chorus | 2758 | CHORUS with FEEDBACK and TONE |
| fx.lane.chorus.flanger | 2713 | the same on FLANGER |
| fx.lane.chorus.comb | 3666 | the same on COMB |
| fx.lane.bad_line | 4365 | BAD LINE: eight bands |
| fx.lane.ice | 4268 | ICE: 88 all-passes at a quarter of the rate, and its echo |
| fx.lane.lamp | 5103 | LAMP, SPEED on its way |
| fx.lane.crease | 4899 | CREASE |
| fx.lane.crease.half | 5792 | the same on HALF |
| fx.lane.singer | 6408 | SINGER: four voices, three formants, at half the rate |
| fx.lane.shortwave | 11683 | SHORTWAVE: a voice in eleven bands, a chord of four, AFTERGLOW ringing |
| fx.lane.shortwave.lite | 8489 | the same as the load control steps it down |
| fx.lane.voice_tune | 6873 | VOICE TUNE: a voice and one on each side |
| fx.lane.voice_tune.lite | 6854 | the same as the load control steps it down |
| fx.lane.crush | 2491 | CRUSH in stereo |
| fx.lane.phaser | 4846 | PHASER in stereo, gliding |
| fx.lane.stutter | 2986 | STUTTER in stereo while a catch repeats |
| fx.lane.resonator | 5031 | RESONATOR, TRIAD, standing still; about 8,000 with movers |
| fx.lane.resonator.pipes | 5031 | the same, PIPES |
| fx.lane.clear | 461 | a line being cleared, 2 KB a block |
| fx.lane.asleep | 553 | AMP, DELAY and ROOM on a silent lane, asleep |
| fx.lane.listens | 2384 | STUTTER between two catches |
| fx.lane.amp | 8808 | AMP on CLEAN, WET at a half |
| fx.lane.amp.lite | 5935 | the same as the load control steps it down |
| fx.lane.amp.crunch | 10787 | the same on CRUNCH |
| fx.lane.amp.lead | 11953 | the same on LEAD |
| fx.lane.amp.bass | 12086 | the same on BASS, the dearest model |
| fx.lane.three | 8518 | CRUSH, DELAY and ROOM on one lane |
| fx.lane.three.moved | 12646 | the same with all four movers of a lane on them |
| fx.scope | 4787 | what a page that draws the sound adds to a block |
| fx.strip | 1600 | a lane's LOW, MID, HIGH and COMP, all off their 0 |
| fx.strip.cut | 1220 | a lane's LOW CUT alone, stereo |
| fx.strip.wide | 598 | a lane's WIDTH alone |
| fx.grit | 2151 | the mix's DRIVE, BITS and RATE, all up |
| fx.comp | 1902 | COMP, -18 dB, 4:1 |
| fx.amp | 8503 | FxAmp, crunch, drive 0.5 |
| fx.amp.first | 13998 | AMP's first block after a reset or a change of model |
| fx.amp.turn | 16026 | every knob of it moved at once; the worst block |
| fx.amp.lite | 4576 | AMP stepped to LITE by the load control |
| pool.tailrung | 24152 | 24 quiet voices ranked and two ended; worst block |
| engine.drum.snare | 3486 | SNARE, one voice struck every 64 blocks |
| engine.drum.kick | 2589 | KICK, as above |
| engine.drum.amp | 4106 | KICK with ENVELOPE in use, struck every 8 blocks |
| colour.busy | 1735 | COLOUR on a mono lane: filter, envelope, drive |
| colour.drift | 2191 | the same with DRIFT at full |
| colour.locks | 1896 | FILTER and PAN locks on ten lanes in one block |
| world.fireflies | 5054 | Flams, 8 flies: one tick |
| world.transport | 208 | the clock, ENERGY 64: one tick |
| world.aftershock | 421 | Seismic, a shock every beat: one tick |
| world.sandpile | 299 | Scree: one tick, the mean |
| world.sandpile.release | 1538 | its worst tick: the avalanche and its nine hits |
| world.owls | 419 | Parliament over a lane that hits every 16th: the mean |
| world.owls.worst | 6385 | that run's dearest tick: what each owl will say |
| world.pawnshop | 641 | nine things that owe the most, over a lane that hits every 16th: the mean |
| world.pawnshop.worst | 2046 | that run's dearest tick |
| world.loom | 452 | satin 8, Mischief 64: the mean |
| world.loom.pick | 1578 | that run's worst tick |
| world.constellation | 226 | Zodiac: the mean |
| world.constellation.step | 965 | its worst tick, LIMIT full |
| world.ringing | 204 | Wedding, Mischief 127, a hit every beat: the mean |
| world.tombola | 4778 | Rattle with eight beads: the mean |
| world.tombola.worst | 6926 | that run's dearest tick |
| world.traffic | 279 | Rush Hour, Mischief 0: the mean |
| world.traffic.step | 6573 | its worst tick: 24 cars, Mischief 64 |
| world.switchyard | 169 | SHUNT and TURNED all the way up: the mean |
| world.switchyard.turned | 5756 | the same, SHUNT turned on every beat: the dearest tick |
| seq.worlds | 1633 | DEMO's steps with two Worlds, four lanes on each: the mean |
| seq.worlds.worst | 10251 | that run's dearest block: up to five World ticks |
| engine.metal | 4156 | CYMBAL, one lane struck every 8 blocks |
| engine.metal.bend | 4610 | the same, its pitch moving every block |
| resolver.idle | 1345 | one block, nothing moved and nobody saying so |
| resolver.note | 1616 | a named sound compared, then a note's eight locks |
| engine.fm | 2406 | BELL, one lane struck every 8 blocks |
| engine.fm.chord | 7163 | CHORD, MIN7: four pairs in one voice |
| engine.fm.chord.bend | 7612 | the same, its pitch moving every block |
| engine.bow | 3724 | CELLO, one lane struck every 8 blocks |
| engine.bow.start | 6345 | the same, every block a note from silence |
| engine.live | 2538 | what came in a beat ago, one lane struck every 8 blocks |
| engine.live.tuned | 4932 | now, seven semitones up: two heads by turns |
| engine.live.turn | 7947 | tuned and held, the dearest block: a part of the search for the next head's place |
| engine.live.hit | 2463 | the last sound, as it came in |
| engine.grain | 20852 | eight grains an octave up, struck every 8 blocks |
| engine.grain.shed | 11471 | the same after both shed steps |
| engine.modal | 6047 | TOM, twelve modes, struck every 8 blocks |
| engine.modal.bend | 5937 | BELL, its pitch moving every block |
| engine.modal.amp | 6291 | TOM with ENVELOPE in use |
| seq.block | 379 | the sequencer alone on the stress scene: the mean |
| seq.step | 15662 | that run's worst block: ten lanes step and queue |
| seq.step.fill | 26430 | the same with FILL held: ten lanes accent and roll |
| seq.step.fill.scale | 26820 | seq.step.fill with a SCALE on |
| seq.step.fill.chord | 29528 | seq.step.fill, every lane on FOLLOWS CHORD under another chord |
| seq.step.thin | 20608 | seq.step with THIN at half on ten lanes |
| seq.step.fill.thin | 28901 | the same with FILL held |
| seq.step.ride | 18148 | seq.step with ten lanes aboard SWITCHYARD |
| seq.step.ride.fill | 25198 | seq.step.fill with ten lanes aboard |
| seq.ride.again | 28065 | a door held after a step's line: the step again |
| stress.step | 144547 | the whole instrument's worst block, locked patches built ahead |
| stress.first | 154863 | the first block of a fresh instrument, with no warm-up |
| stress.mix | 150816 | the full mix from PLAY with AMP, CHORUS, REVERB and COMP |
| stress.mix.movers | 155658 | stress.mix with the mix's four movers on |
| stress.movers | 160718 | stress.mix with four movers on every lane |
| stress.step.late | 142741 | stress.step, every locked patch built in the interrupt |
| stress.rest | 18938 | that instrument after STOP, rung out |
| stress.wires | 144448 | stress.step.late with every cable at work |
| stress.voices | 114263 | 24 held voices, the load control at its bottom: worst block |
| stress.kit | 116865 | a kit lands on its dearest line, six engines change |
| stress.songkit | 154640 | the same, changed by the song itself |
| stress.song | 138530 | another song comes in on a downbeat |
| rec.round | 3351 | a take in bars going round on the REC page |
| rec.line | 4661 | the line input heard and drawn on the REC page, a take running |
| mover.waves | 3723 | forty movers' waves, half WITH SONG |
| mover.lanes | 11576 | forty movers as a song plays them |
| mover.hits | 11260 | the same, all on other lanes' hits, with GLIDE |
| mover.loud | 2220 | how loud each of ten lanes sounds |
| mover.glide | 14007 | the same with every RATE clicked every block |
| mover.notes | 25421 | one PRISM lane, six notes, two movers on EACH NOTE |
| mover.chord | 23479 | the same six struck at once |
| lane.slide | 24875 | those six, each on a glide of its own |
| mover.colour | 26883 | FILTER, LEVEL and PAN of ten lanes on movers |
| song.land | 9867 | the interrupt's half of a plain song change |
| song.land.most | 39732 | the same with every map, phrase, step and lock in use |
| song.land.ground | 27635 | the same without a card on the first slot |
| stress.card | 140835 | a card that closes every lane's filter lands |
| stress.replay | 149318 | a card makes every lane repeat its last bar |
| stress.knobs | 174440 | the stress scene, the song gliding 16 knobs |
| stress.pedal | 236011 | MORPH sweeping 32 knobs, with no load control |
| hold.longest | 15148 | the longest the panel holds the sound off |
| hold.pedal | 12760 | the same for MORPH's pedal |
| pass.pedal | 85880 | one pass of the main loop while that pedal moves |
| pass.list | 662618 | working out one picture of PRISM's filter page |
| pass.home | 485360 | working out one picture of HOME |
| pass.keep | 336064 | the longest pass of keeping that song while it plays |
| pass.tune | 345229 | the scale on LIVE's page working out one low note, at most 30 times a second |
| stress.retune | 225456 | six MODAL lanes, every knob moved in one block; with ENVELOPE at rest it is 193195 |
| screen.page | 7021990 | one page opening, in the main loop: not a block |
| engine.compile | 1923 | the dearest `compile()` without `kDearCompile` |
| engine.compile.dear | 12820 | the same for engines marked `kDearCompile` |
| sampler.voice | 3930 | KICK_808, both filters on, the low pass sweeping |
| sampler.grit | 6271 | the same with GRIT |
| sampler.fine | 5103 | sampler.voice a fifth up, read twice a sample |
| sampler.bend | 4003 | sampler.voice bent a semitone |
| sampler.noteon | 6611 | four sampled lanes' notes starting in one block |
| engine.string | 4231 | PIPE, one lane struck every 8 blocks |
| engine.string.amp | 19359 | the hit's block: a low PLUCK its ENVELOPE has brought down, struck again. Not the most: a second hit within its first period (31 ms at TUNE 240) lowers the rest of the line at once, about 13 % of a block |
| engine.prism.va | 4868 | VA: SAW BASS, one lane struck every 8 blocks |
| engine.prism.va.hicut | 5922 | the same with HI CUT 9500 Hz |
| engine.prism.va.grit | 10113 | the same through GRIT |
| engine.prism.pwm | 5779 | PWM PAD, as above |
| engine.prism.supersaw | 3038 | HYPER, as above |
| engine.prism.supersaw.stack | 3359 | SUPERSAW with STACK 4 on the square |
| engine.prism.wavetable | 4324 | GLASS, as above |
| engine.prism.wavetable.card | 4989 | GLASS on a card's bank |
| engine.prism.wavetable.card2 | 6837 | the same with OSC 2 on that bank |
| engine.prism.fold | 3792 | FOLD PLUCK, as above |
| engine.prism.chip | 3379 | CHIP ARP, as above |
| engine.prism.additive | 3614 | DRAWBAR, as above |
| engine.prism.formant | 3624 | CHOIR, as above |
| engine.prism.pd | 5065 | PD KEYS, as above |

## Kernel ceilings

Absolute limits on peak rows, because a peak can creep inside the 3% a change may take. A kernel over its ceiling fails, whatever its row says.
A ceiling is the count when it was set plus 3%, unless its row says otherwise.

| Kernel | Ceiling | Why |
|---|---|---|
| seq.step | 17032 | The sequencer's worst block |
| seq.step.fill | 28381 | The FILL peak |
| seq.step.fill.chord | 30949 | The FILL peak with every lane following a chord that is not the one its notes were written over |
| seq.step.thin | 21455 | Ten lanes' cuts are worked out a lane a block, at PLAY and on a new Ground too (all in one block: 84,798) |
| seq.step.fill.thin | 30899 | THIN's cuts at the FILL peak |
| stress.step | 170049 | The whole instrument at the step where ten notes start, prebuild on time |
| stress.movers | 177781 | Forty movers at work must fit in a block of their own (180,000) |
| stress.step.late | 177664 | The bound the governor must assume (no prebuild) |
| stress.voices | 168350 | The most a full voice pool may cost once the governor has taken every rung |
| stress.kit | 157638 | A kit change on the busiest step, so a landing stays near the step it lands on |
| stress.songkit | 177912 | A kit change written into a song lands on downbeats, so it stays near the downbeat it lands on |
| stress.song | 170014 | A song that comes in on a downbeat stays near the scene's own worst step |
| stress.card | 173919 | A card on every lane (a dealt song lands them on downbeats), so a landing stays near the downbeat it lands on |
| stress.knobs | 205130 | As many knobs as a song can hold, all moving, on the busiest step |
| stress.pedal | 266036 | A pedal's move is followed one lane a block and never on a step line |
| hold.longest | 15422 | What the longest hold adds to a block has to fit beside the block's own work (shipped songs peak at 72%) |
| hold.pedal | 13900 | It comes at every pass, so it must fit beside any block but the very dearest: count plus 9% |
| stress.retune | 232220 | Every lane's sound changing at once on the dearest engine |
| engine.compile | 1933 | One per cent of a block: ten lanes can change in one. An engine that needs more takes `kDearCompile` |
| engine.compile.dear | 13531 | Seven per cent of a block, one lane a block |
| fx.chorus | 3944 | LFO and glides stay at control rate |
| fx.duck | 826 | The envelope stays in straight pieces of 16 |

## Not gated

What an engine's voice or a lane's effect costs is its `cost()`, held to the emulator by `tests/qemu/costs.cpp` and `lane_costs.cpp`. What a card measured: the log in `docs/BOARD_TESTING.md`.
