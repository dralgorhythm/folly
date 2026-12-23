# Memory ledger

What each memory region of the board firmware may spend, checked on every pull request by `tools/mem_ratchet.py`
in CI's ARM job (the PR's link against its base's, same runner, same toolchain).

Who owns what: the board deputy owns the measured numbers, the build-order deputy owns the budgets, the audit
deputy owns the floors and the ratchet rules. **Loosening a number here (a larger growth, a smaller floor, a row
removed) needs a manifest file in [docs/manifest/](manifest/README.md)**; CI checks that (`tools/check_manifest.py`).

## Rules

For each region, `delta` is the PR's used bytes minus its base's, and `free` is region size minus used.

1. **Growth.** `delta` may not exceed the region's growth per PR.
2. **Floor, once met, holds.** If the base has at least `floor` bytes free, the PR must too.
3. **Floor not yet met is a ratchet.** If the base has less than `floor` free, the PR may not use more than
   the base (`delta <= 0`), so the region only gets better until a merge lifts it over the floor.
4. **ITCM has no free-bytes floor.** `tools/gen_itcm.py` picks the functions that miss the instruction
   cache, and `tools/board_cost.py --itcm` adds what whole songs wait for most, up to `gen_itcm.py`'s `--budget`; the rest of the 64 KB is free on
   purpose and is spent
   by raising the budget with a manifest file and a board row. Its gate is that the ITCM region's used bytes fit that
   budget (the default in `gen_itcm.py`, read from there), and a layout tripwire: `tools/itcm_cover.py` walks the call graph from the render
   and every per-segment entry reached through a pointer (engine rows, COLOUR) with gen_itcm's own rules, and holds the
   HOT_FIRST bytes placed in ITCM to the line below: more than 512 B under fails (a rename that left the voice in flash,
   #285 on v10: 23.7 KB to 8.3 KB), and so does more than 512 B over: raise the line in the same PR (a tightening).
   A real shrink lowers the line with a manifest file. The share and the hot code in flash are reported, not gated:
   cached flash is as fast for a hot loop (K0, K3B, K6C).

ITCM hot bytes placed: 9408 B

Samples' room, at least: 5120 KB

The samples and the recordings get the SDRAM that is left when all else has its own (`Card::allocate`). `tools/sample_room.py` runs the start-up in an
emulated core and fails under the line above; `--spends` says who took what. 1 MB is 12 s of mono recording, and three of the heaviest kits may be wanted
at once (4.3 MB: the one that plays, the next slot's, the waiting song's). A PR that needs the room lowers the line, with a manifest file.

The numbers are bytes. SDRAM is not a link-time region: what counts there is the samples' room, above.

## Regions

<!-- tools/mem_ratchet.py reads this table: region, floor (free bytes, or -), growth per PR (bytes). -->
| Region | Floor (free bytes) | Growth per PR (bytes) | Why |
|---|---:|---:|---|
| FLASH | 24576 | 8192 | 24 KB is never spent, the room the plain half of `DBOY_PACKED_PANEL`'s A/B needs, until that option has passed on a board: the panel's code run from SDRAM as the drawing code is, 40 KB more. Then it is 64 KB again (as it was until 2026-12-23). A card build needs 16.8 KB for `DBOY_BOARD_SESSION` alone and about 24 KB with every staged option; a kernel is about 3 KB. (One-offs so far: the Folly splash, PR 429, 32768; F03 #309, PR 508, 16384 for the phrases, the card reader and the SOURCE page; W1, PR 557, 20480 for the sequencer, harmony and world slots at -O2, back to 8192 in W2's ledger edit, PR 564. While FLASH sits within 10 KB of the floor, a PR that adds flash trims the same in the PR unless the integrator signs off.) |
| RAM_D1 | 24576 | 30720 | 24 KB floor; `app::Sequencer` (29 KB, the note queue) came in for #1193, 1024 again after it; met by S03's pools (synth, sampler) and amp slots (about 69 KB free after them), so it now holds. (PLATE's short lines, 32 KB, `fx/FxPlate.h`, which take 2.3% of every block off the board, estimated, came in with a one-off growth of 34816) |
| DTCMRAM | 8192 | 1024 | 8 KB floor; `audio::EngineLanes` (20 KB, the patches every sounding voice reads) came in with PR 1269, `fx::lane::LaneRack` (6.6 KB, what the lanes' effects remember) for #1193; 1024 again after it. (The one PR that moved the 16 KB stack here after K1 had 17408; back to 1024 since S12's ledger edit) |
| ITCMRAM | - | - | gate: used bytes fit `gen_itcm.py --budget` (rule 4) |

SDRAM spends (their sum is gated, by the samples' room; the heap never frees and is sealed after start-up, `memory/SdramHeap.h`, so each is taken once at boot): PRISM's card banks (audio::WaveBanks, #368): 24 slots × 32 KB (64 frames × 257 int16 = 32,896 B a slot), 789,504 B, plus its directory and names, 794,872 B in all (sizeof); taken only when the card has `/FOLLY/PACKS/PRISM/BANKS.NPK`, before the samples' share is sized. Audio reads a slot only through a live Ref (even generation, id set after the bank is fully written). The song that waits for its bar line, then the one that left (`Transport::song.other`, `app/SongSwap.h`, W35): one `Project`, 167,304 B (sizeof), taken in main() with the staged kit. The lines of the lanes' own effects (`cap::kLaneFxRunning` of `cap::kFxLineBytes`): 12 x 128 KB = 1,572,864 B, taken in `FxSection::init`, before the samples' share is sized, whether or not a song uses them. The sound pages read (fx/lane/LaneScope.h, #1241): 2,048 int16 for each of ten lanes and the mix, 45,056 B, taken in FxSection::init; written only while a page asks. What FX keeps of the steps' locks of the effects it passes (`app/modes/SlotPages.h`, HeldLock): as many as sixteen full Grounds hold, 65,536 B in the Ui. What is unpacked at start-up (`memory/Packed.h`), 1 MB at the end: texts, tables, the pages' and panel's code, and 58 KB that stay there after they are copied to ITCM.

## Screens

The bus cost of the worst frame of each view **while playing**, in tiles (32 x 20 px): since W16 the board's `Lcd::present()` sends each
changed tile as the window around what changed in it, so a frame costs its pixels sent plus 24 a window (the window's set-up), over 664
(a whole tile, so a whole tile still counts 1); the test also prints how many tiles changed. Counted by the board's own presenter on the host's fake bus (`tests/app/test_screen_budget.cpp`: two bars at 30 frames a second; the frame of a key press is exempt; the
FILTER row turns an encoder every frame). Design L19 sets the direction: about 60 tiles a frame during play, no idle
animation. **Budgets ratchet down only**: lower a row when a change beats it (the test prints the new number); raising
one needs a manifest file in [docs/manifest/](manifest/README.md).

<!-- tests/app/test_screen_budget.cpp reads this table: view, budget (the worst frame's bus cost, in tiles). -->
| View | Budget (tiles) | Today |
|---|---:|---|
| PLAY playhead | 100 | every lane's swatch lights and fades as it sounds, a flare runs over the embers and ROOT's light brightens with its lane, every frame; mean 32 (22 ms the dearest picture, estimated); one tick per lane on its own track (U01b, HOME C), the lane pill's lit lane marks and the BAR capsule's beat (U05) |
| PLAY worlds | 57 | swatches and embers as PLAY playhead, mean 21; the demo with every lane on: a mark a hit on the lanes the worlds play (B7) |
| STEP playhead | 24 | the BAR capsule's beat (U05) |
| tracker playhead | 61 | two full strips (the playing row moves), the BAR capsule's beat (U05) |
| FILTER turn | 234 | PRISM's FILTER page while CUTOFF turns and the lane plays: the northern lights stand on the curve, so every ray it moves is redrawn (over a 33 ms frame at 0.15 ms a tile, while turning only) |
| MIX pump | 28 | nine lanes ducked by the kick: their faders drop at each of its hits and ride back up |
| COLOUR hits | 171 | the surface swells and every hit rolls through it, the light on the floor and its repeats beat with it (gfx/pages/ColourPicture.cpp): about 24 ms a picture, 33 at the most with every knob up, by estimate (emulated M7, K9's send time) |
| MIX filter | 159 | the mix's filter as a wave that comes in, while its knob turns (gfx/pages/MixPage.cpp) |
| MIX eq | 202 | EQ's fountains, all ten lanes struck at once twice a second as loud as the limiter lets a mix be, while its knobs turn; a loud Starter with every knob up takes less (gfx/scenes/Fountains.cpp) |
| MIX comp | 86 | COMP's cider press, every lane struck twice a second: the plate, the apples and the jar move with what it takes away (gfx/scenes/CiderPress.cpp) |
| MIX pump page | 210 | PUMP's sunflowers, nine of them bowing twice a second (gfx/scenes/SunField.cpp) |
| MIX delay | 212 | DELAY's lake, as on FX |
| MIX reverb | 191 | REVERB's fjord, as on FX |
| FX delay | 82 | a lane's DELAY: the lake as on MIX, half as busy: one lane's echoes (gfx/pages/SlotPage.cpp) |
| FX room | 214 | ROOM's shores, all out of the mist and lit by every hit; a glide from one preset to another costs up to 270 for five pictures |
| FX chorus | 84 | CHORUS's sea, two shoals after the turtle |
| FX crush | 75 | CRUSH's rice hill (gfx/scenes) |
| FX phaser | 40 | PHASER's lavender: smoke and the front row; the clouds and their shade stand until the sweep's place is told |
| FX stutter | 160 | STUTTER's gramophone: the record turns, and its petals with it (gfx/scenes/Orchard.cpp) |
| FX amp | 105 | AMP's forge: the fire goes with the lane, the smith strikes on a hit (gfx/scenes) |
| FX empty | 146 | an empty place: the lane's own sound as one hill (gfx/pages/FxPicture.cpp) |
| PRISM osc | 81 | the northern lights (gfx/PrismFace): the fox runs under them while the lane sounds, and the rays over it leap as loud as the note |
| PRISM osc 2 | 193 | the wave and the lights standing on it swell with each note, and one wave melts into the next (gfx/PrismFace) |
| PRISM voice | 30 | the strings on the keyboard swing while the note is loud, their lights with them |
| PRISM filter | 178 | the northern lights stand on the curve and move with it while the envelope falls; ENV's flag blows out on the hit |
| PRISM amp | 10 | a bead on the envelope |
| PRISM filter 2 | 199 | two curves move while the envelope falls and the lights with them (L19 aim ~60: over; under 33 ms a picture by estimate) |
| PRISM grit | 194 | as PRISM osc 2 |
| DRUM excite | 113 | the rain garden (gfx/scenes): a drop falls from a leaf into each pond and a bright ring runs out, one for every hit still on its way; the frogs leap, call and blink |
| DRUM body | 113 | as DRUM excite |
| DRUM more | 81 | the two layers' waves swell with each hit (gfx/HitFace.cpp) |
| MODAL body | 145 | the autumn pond (gfx/scenes): the mallet falls, six rings light one after another and dim each over its own decay, the koi leaps and swims back |
| FM excite | 57 | the tank (gfx/scenes/Aquarium): two jellyfish and the chord's small ones open and close, a hit lifts them and shakes their hems, fish go round the reef, two cats watch |
| METAL body | 149 | the porch in the snow (gfx/scenes): the hit swings the chimes in turn, two lanterns light the air round them over their DECAY, two banks of mist drift, the hare crosses now and then |
| GRAIN cloud | 64 | the field (gfx/scenes): rain falls into the wheat, a gust bows one clump after another, crows glide over; with SCAN up the clouds drift too |
| STRING body | 78 | the washing line (gfx/scenes) swings with all that hangs on it while DECAY rings, and the bird flies to the aerial and back |
| WORLD fireflies | 33 | U05: the BAR capsule's beat; U04: the clusters' glows step as they near a flash (8 sizes) and a flash dies down in 4 steps in its lane's colour; the moon steps 16 phases a cycle; over a static backdrop (0 tiles) |
| WORLD sandpile | 42 | the hopper slides to the marked heap and its grain falls; a wave throws a grain to each neighbour and lights the ground it crossed; the sun glides over (R14) |
| SAMPLER sample | 92 | a light runs along the sample's rocks where it reads and fades behind it, Fern runs from stake to stake, the surf comes in (gfx/scenes/Beach) |
| SAMPLER loop | 101 | the wave swells with each hit and a light goes round the loop at its own pace (gfx/pages/Sound.cpp) |
| SAMPLER slice | 129 | the pieces lie on the water and bob, the one that plays lights up and a light goes over it (gfx/pages/Slices.cpp) |
| SAMPLER filter | 173 | the same beach at the edge of the water: the filter's curve is a wave as wide as the page and moves all the time, the surf, the fire and the kite with it (wide on purpose: the wave is the picture; about 29 ms at 0.15 ms a tile) |
| SOURCE world | 22 | the world that plays the lane, by night, and the lane's last pass |
| SOURCE ring | 112 | a light hops from stone to stone and lands as each sounds: it lights the stone and the air round it, and a ripple runs out over the grass (mean 44; about 20 ms at worst by estimate) |
| SOURCE phrase | 71 | the same in a row, a ratchet's stones side by side (mean 39; about 25 ms at worst by estimate) |
| SONG roll | 46 | the sheet being played: its bar crosses, its worlds punch their holes, and it turns a bar |
| SOUNDS trial | 25 | the ring round the sound on trial opens with each note it plays; the field stays (mean 5) |
| SOUNDS turn | 105 | a hand on BRIGHT and LENGTH, four clicks a second: a click changes the sleeve, the name and the trail once (mean 17) |
| MOD movers | 232 | four balloons at work, each going the whole of its reach, streamers, light on the ice and cats |
| MOD one mover | 73 | the mover opened: its balloon, and the bar on a string with a light going along it |
| HARMONY keys | 123 | nothing moves inside a bar; at a bar line with a new chord the pad, two panels, the keys and the bar counter do, once (mean 1; the Ground is as long as its eight chords, W69) |
| WORLD ringing | 25 | S03 Bell Tower: a row slides the row mark on the pinned lead and the struck bell swings mouth up with sound rings beside it; the lead itself is static |
| WORLD loom | 152 | S05 Warp and Weft: the shuttle flies across in half a step laying the weft, over a warp that never changes (mean 25); the worst is the bar's wind-on, which rolls the cloth down over one step (L19 aim ~60: over) |
| WORLD aftershock | 47 | S02 Echo Hall: four balls bounce along the chalkboard (mean 45 by film, 16 here), each landing throws chalk; the newest roll's dotted path dims as its ball flies it |
| WORLD constellation | 31 | S06 Night Map: the line glides across a fixed sky and lights the stars it crosses, a thread from it to each |
| WORLD tombola | 42 | S07 Raffle: the beads (MISCHIEF 40: the crane knocks one sideways), the gravity arrow (a click at a time), the struck wall's sparks (#590); the hexagon is fixed |
| WORLD traffic | 89 | S08 Rush Hour: fourteen cars glide with a smear behind each, so every frame redraws each where it was and is; a car, its line and its flag light as it sounds (L19 aim ~60: over; was 102 with cars that hopped a step at a time; 2 are Fern running by the sheep) |

## Kernels

Instructions per audio block (`I2S_BLOCK_SIZE` frames) per kernel on the Cortex-M7 as QEMU runs it
(`tools/qemu_kernels.py`: mps2-an500, `-icount`, the firmware's own objects and flags). Deterministic, so gated exactly:
**a change that moves a kernel more than 3% against main, past 3% of its row, fails** (audit-plan §1.1), up or down (write the row in that PR: a row that lags stops gating), and so does the change that takes one more than 10% off its row, however small its step. A smaller step prints and is not written: two changes that each move one total by a little then never conflict here.
**A row is a gate, not the measurement:** what a kernel costs today is the count the ARM job prints for main. Instructions, not cycles: the board deputy's
DWT runs give the per-kernel ratio to cost units. A kernel without a row fails until its row is added, and so does an engine or world in the registries that no row measures. The rows are CI's
numbers (the ARM job's apt toolchain on ubuntu-latest); another arm-none-eabi-gcc counts a few percent differently.

Toolchain: `arm-none-eabi-gcc (15:14.2.rel1-1) 14.2.1 20241119`

<!-- tools/qemu_kernels.py reads the Toolchain line above and this table: kernel, instructions per block. -->
| Kernel | Instructions per block | What runs |
|---|---:|---|
| fx.reverb | 4616 | FxReverb, size 0.7, 2.5 s (PLATE, the default since #296; mono bus since P20 #292; flat loop + written-out input allpasses #361: 9018 -> 6549; a stage at a time + one wrap scan per pass of the ring #361: 6549 -> 4789; bit for bit; local gcc 13 count 4786, scaled to CI). Instructions are the small part of it on the board: the ring's cache lines are most, which is why the short lines sit in RAM_D1 |
| fx.reverb.size | 6143 | The same with SIZE turned end to end without a pause (#297): a line always on its way to its new length, its read and taps faded a block ahead. Still, it is the row above |
| fx.duck | 767 | Duck (N09): a start in every block and one ducked fader (CI, after X10b: the section also asks PUNCH whether it runs; W2: the envelope in straight pieces of 16, local gcc 13 scaled) |
| fx.pump | 1738 | PUMP with FOLLOW up: the dip worked out from the source's own sound, and one ducked fader |
| fx.punch | 2058 | PUNCH (X10b) on the mix: COLOUR's filter in stereo, a low pass half way down (about 0.4 u; 0 at the centre) |
| fx.punch.rec | 1143 | PUNCH holding REPEAT at the centre: it records the mix into its int16 ring (about 0.17 u; W4: fx::store16 rounds to nearest, local gcc 13 count 835, scaled to CI) |
| fx.punch.repeat | 1399 | REPEAT looping a sixteenth: one int16 head plus the seam crossfade (about 0.25 u; local 1155) |
| fx.punch.stop | 3782 | PUNCH's TAPE stopping over a half note (M17, fx/FxTape.h): the mix recorded, one stereo head read between four samples, the brake (about 0.47 u; still or at the centre it costs next to nothing) |
| fx.punch.wobble | 3783 | TAPE wobbling, the knob at its end: the same head, moved by a wow and a flutter worked out once a block |
| fx.limit | 640 | The master limiter (M17, fx/FxLimit.h) on a mix under its knee: MAIN's gain and the meters, as every block pays (the loop it replaced did the same work inside render()) |
| fx.limit.work | 1867 | The same turning a loud mix down: the envelope and its gain on every sample (about 0.15 u more) |
| fx.delay | 3520 | FxDelay, 375 ms, feedback 0.45 (W2: the return and dip glides on fx::Ramp; W4: the line as int16, half the SDRAM lines a read and a write pull, about 18 instructions a sample dearer; local gcc 13 scaled) |
| fx.chorus | 3829 | FxChorus (W2: LFO, glides and tone at control rate, 16 samples, local gcc 13 scaled) |
| fx.tone | 1002 | FxTone: the mix's LOW, MID and HIGH off their 0, stereo; nothing at 0 |
| fx.lane.none | 271 | the bench itself and a chain with nothing in it: its copy of the input, and the pool's look for a line to clear (a lane with empty slots is not called at all once they are wired) |
| fx.lane.delay | 2835 | DELAY, DIGITAL, an eighth dotted, WET at a half: one mono int16 line, with the lane's host (the dry kept, WET, the watch for silence) |
| fx.lane.delay.tape | 3461 | the same on TAPE: wow, flutter and the soft clip in the loop |
| fx.lane.delay.lores | 3217 | the same on LORES: held samples and steps in the loop |
| fx.lane.room | 4920 | ROOM at half the rate: three diffusers, four lines through a Hadamard, two diffusers in the loop |
| fx.lane.chorus | 3325 | CHORUS: one line read at two moving points, FEEDBACK and TONE |
| fx.lane.crush | 2442 | CRUSH in stereo: held samples, steps that follow the lane's level, TONE, loudness kept |
| fx.lane.phaser | 4288 | PHASER in stereo: six all-passes a side at a corner that glides over the block, FEEDBACK, TONE |
| fx.lane.stutter | 3841 | STUTTER in stereo: a catch that never ends, each repeat slower than the last (read between the ring's points), TONE, the ring taking the next slice |
| fx.lane.clear | 712 | a line that held an old sound, 2 KB of it cleared a block, 64 blocks for a whole one |
| fx.lane.amp | 10946 | AMP on CLEAN, WET at a half: the amp a part had, lent to a slot, its level listened to and evened |
| fx.lane.amp.lite | 6440 | the same as the load control steps it down (fx/AmpLite.h) |
| fx.lane.amp.turned | 14730 | BASS with WET at a half: the dearest model, and 1,194 of it turn the lane's own sound as the amp turns it (#1327). CRUNCH and LEAD do the same; CLEAN and LITE don't |
| fx.lane.three | 9418 | CRUSH, DELAY and ROOM in a row on one lane, the fullest a lane gets of these |
| fx.lane.three.moved | 12358 | the same with all four movers of a lane on them: each effect takes new values every block |
| fx.scope | 4485 | what a page that draws the sound adds to a block while it is open: ten lanes and the mix at half the rate, mono, with their loudness (#1241). Unasked it is a compare |
| fx.strip | 1551 | a lane's LOW, MID, HIGH and COMP, all four off their 0, in stereo, with the bench's copy (#1186): one loop. A lane with all at 0 is not called |
| fx.grit | 2116 | the mix's DRIVE, BITS and RATE, all three up (#1242). At 0 it is a compare |
| fx.comp | 1894 | FxComp, -18 dB, 4:1: one gain every 8 samples with MIX and MAKEUP in it (was 4870 on CompEffect, in part in double) |
| fx.amp | 10260 | FxAmp, crunch, drive 0.5 |
| fx.amp.first | 16585 | FxAmp's first block after a reset or model change (B16: one refresh, was ~89k local) |
| fx.amp.turn | 19506 | The same amp with every knob moved at once (W28), as a sound that brings its amp does: the refresh, then the 10 ms glide of the cab and the tones re-resolved every eighth sample; worst block. By a setter a knob and every sample it was the 23% of a block that made K9's 114% |
| fx.amp.lite | 4641 | FxAmp, crunch, drive 0.5, stepped to LITE by the governor (W17: fx/AmpLite.h) |
| pool.tailrung | 22825 | The governor's tail rung (W13 B, audio/VoicePool.h endQuiet) at a full pool of 24 KICK voices under -40 dB, worst block: ranking the pool (about 1,350) and two voices ended through the steal fade (each fade renders the voice's next 64 frames now). The same block without the rung renders those 24 kicks, about 93,000 (24 x engine.drum.kick): the two it ends stop costing after their fade |
| engine.drum.snare | 3200 | Drum, SNARE (tone + band noise), one voice re-struck every 64 blocks, two 16-sample segments per block |
| engine.drum.kick | 2409 | Drum, KICK (two tones), as above |
| colour.busy | 1847 | COLOUR on a mono lane: filter + envelope + drive |
| colour.drift | 2354 | COLOUR busy as above with DRIFT at full: a drifted hit every 8 blocks (three draws, the level ramp on the lane sum, the tone moving the cutoff) |
| colour.locks | 2415 | A step's COLOUR locks taking hold on ten lanes in one block (release review A12): FILTER and PAN move on each, so `colour::lay` works out one cutoff and the gains again, not the whole patch. About 230 instructions a lane; a lock on PAN or LEVEL alone costs no libm call. The most a step can ask (every lane, five libm values each) is about five times this |
| world.fireflies | 5054 | Fireflies, Flams preset, 8 flies: one tick (a tick falls in at most one block) |
| world.transport | 209 | Transport (world zero, plain steps), ENERGY 64: one tick |
| world.aftershock | 398 | Aftershock, Seismic preset, a shock every beat (all rolls live): one tick |
| world.sandpile | 299 | Sandpile, Scree preset (7 x 7, scattered, a release every 2 bars): one tick, the mean (includes the release plan counted ahead, kPlanWaves waves a tick, W04b) |
| world.sandpile.release | 1550 | Sandpile's release, worst tick: the 120-cell avalanche from its grain (one step before the window) to the downbeat: the plan counted ahead kPlanWaves waves a tick, then its nine hits (was 10,725 in one tick before W04b) |
| world.loom | 468 | Loom, satin 8 three up, Mischief 64 (a thread-error draw a warp a pick): one tick, the mean |
| world.loom.pick | 1588 | that run's worst tick: a pick's 16th (eight ranks of the draft, eight error draws, the float counters, the first warps the shuttle crosses) |
| world.constellation | 229 | Constellation, Zodiac preset (a beat a sector): one tick, the mean (a step's stars are looked at on its first tick; local gcc 13 count 205) |
| world.constellation.step | 973 | Constellation's worst tick: the lodges at two beats a sector and LIMIT full, the step start that reads the widest sector's stars and the next one's for TENSION (local 920 after Loom joined the build) |
| world.ringing | 208 | Ringing, Wedding preset (Stedman Triples on eight, 16th triplets), Mischief 127 (calls and clips drawn), a conducting hit every beat: one tick, the mean |
| world.tombola | 4809 | Tombola, Rattle's knobs with all eight beads (every pair checked, none settling): one tick, the mean |
| world.tombola.worst | 6958 | that run's dearest tick (W07) |
| world.traffic | 279 | Traffic, Rush Hour preset (14 cars, LIMIT 5, 64 cells, 4 flags), Mischief 0: one tick, the mean (a model step every 24th tick, passes sounded on theirs) |
| world.traffic.step | 6573 | Traffic, worst tick: the step tick with the most cars (24, LIMIT 5, 64 cells, 4 flags) and Mischief 64 braking: the four rules, every flag pass placed and spaced, the readings |
| seq.worlds | 1222 | Sequencer::process on DEMO's steps with Fireflies (FLAMS) on A and Sandpile (SCREE) on B, four lanes on each through every COMBINE, B hearing a fly lane: the mean (a world tick every ~8 blocks; the worlds' own ticks included) |
| seq.worlds.worst | 7475 | that run's dearest block: one slot's tick and its taps, alone in its block (one of a step, slot A, slot B per block) |
| engine.metal | 4014 | Metal engine, CYMBAL (the 808 cluster, both bands, high-pass), one lane re-struck every 8 blocks |
| engine.metal.bend | 4446 | As above with the pitch moving every block (`ModIn::bend`, W100): six increments worked out again |
| resolver.idle | 2595 | Resolver (S12): one block's recompose, ten sounds (X04), nothing moved: head, params and COLOUR (#350) compared (the check it replaced, a memcmp per part, was 2,571) |
| resolver.note | 3221 | Resolver: a recompose with one knob moved, then a note's eight locks resolved over eff |
| engine.fm | 2337 | FM engine, BELL (one carrier + modulator pair), one lane re-struck every 8 blocks |
| engine.fm.chord | 7163 | FM engine, CHORD (MIN7: four pairs in one voice), as above |
| engine.fm.chord.bend | 7612 | As above with the pitch moving every block (`ModIn::bend`, W100): four pairs' increments and band limits. DRUM, PRISM and GRAIN work out their pitch at control rate anyway, so their own rows hold it |
| engine.grain | 22387 | Grain engine, eight grains an octave up (Hermite, spans copied from SDRAM), one lane re-struck every 8 blocks |
| engine.grain.shed | 12231 | As above after both shed rungs (straight-line reads; the overlap was already falling) |
| engine.modal | 5908 | Modal engine, TOM (twelve membrane modes, the bend always moving), one lane re-struck every 8 blocks |
| engine.modal.bend | 5816 | Modal engine, BELL with the pitch moving every block (`ModIn::bend`, W100): every mode's coefficients, as engine.modal's own fall does |
| seq.block | 306 | Sequencer alone (null sink), the stress scene (`app::makeStressProject`) playing: the mean over 1,024 blocks. #456: +1 test a block (a lane PRINT rewrote, `Transport::reread`) |
| seq.step | 15856 | Sequencer's worst block in the same run: a step boundary where ten lanes read their step, place and queue their notes (K2's 11.3 u block; about 36,600 on v10 before the 32-bit tick maths, the slot heap and one lock search per step). Skipping the search on unlocked steps (`Ground::locked`, #415) is invisible here by construction: this scene locks every even step and QEMU models no SDRAM misses. The board's seq_worst `stepRead` sub-row measures it. X03b B1 (#425): +705 for each start reserving its locks by handle (NoteSink::reserveAhead, a virtual call per start; the null sink keeps none). #456: the early read shared with the re-read (`readEarly`), +1.3% |
| seq.step.fill | 22353 | The same scene with FILL held from PLAY (P03, app/Energy.h): the worst block is the bar's last step at Peak, where all ten lanes accent and roll (three hits each, thirty notes queued). CI's count scaled by the last change's local ratio (X03c #444: a queued start without its Lock[], CI 25,663) |
| stress.step | 159395 | The whole instrument on the same scene: its worst block in 600, the step where ten notes start (sampler hits, locked patches, voices, effects), with the main loop's `prebuild` before every block (P11 #235): the best case |
| stress.first | 166955 | The first block a fresh instrument renders on the same scene, PLAY down, no warm-up blocks: the step's ten starts with nothing built by an earlier block. What an engine builds on its first note lands only here (K3: CATHODE's PD tables, built in the interrupt, made this 294,000 and a 36 u block on the board; now built at boot) |
| stress.mix | 153251 | The full mix from PLAY with an amp, the chorus, the reverb and COMP on, the load of the block before and the cycle counter fed as on the board (W29): worst of two seconds, the block where every effect wakes included. **A block is late from about 180,000** (93%, K9) |
| stress.movers | 168329 | stress.mix with the most movers there can be (W100): four at work on every lane, a filter sweep, a sweep of the reverb send, a pan and a vibrato each. The movers add about 23,000 at the worst block. Under the 180,000 a late block starts at because a note that waits for room now waits until a given-up effect is gone (`kStartWait` 12 to 16 blocks, 2.9 ms more in a full mix); 183,162 with 12 |
| stress.step.late | 163287 | The same with no prebuild: every locked patch built in the interrupt. **The bound the governor must assume**: a main-loop pass under a redraw (52-80 ms) can outlast a 16th (86 ms at 174 BPM). (P11 measured on top of #295 before PLATE: no prebuild and no curve tables 188,752, with both 175,811, local gcc 13) |
| stress.voices | 136406 | K6's voice stress (24 held voices, the whole pool (16 when this row was made), three lanes of chords) with the ladder at its bottom, worst block. Before the governor's voice cap reached the lanes it was 251,341: 91 overruns on the board with every rung taken |
| stress.kit | 171610 | The stress scene when a kit lands on its busiest step line, six lanes changing engine: the governor's ladder and every moved sound's patch on top of the step's notes. 211,525 before the ladder stopped working every sound out twice and copying a part for each action it tries (release review A14) |
| stress.songkit | 165450 | The stress scene when the song itself changes the kit on a slot's downbeat (six lanes changing engine, a card on every lane's COLOUR): the player's own sounds put away, then the landing of stress.kit |
| stress.song | 165615 | The stress scene when another song comes in on a downbeat and plays its row (W35, W66; app/SongSwap.h): six lanes change engine, the sounds, the effects and the Ground change places, a card lands on the new song's first step. The plain case: no slices, loops or phrases in use. The song's knob moves are not on the line (the main loop brings them) |
| mover.waves | 3932 | A mover's waves (audio/MoverWave.h, W100): forty of them, four on each of ten lanes, all seven waves, half WITH SONG and half runs from a note, each smoothed. 2.0% of a block; a mover at DEPTH 0 is not asked |
| mover.lanes | 11474 | Forty movers as a song plays them (audio/Movers.h, W100): ten lanes of two waves, a World and VEL on four targets, a hit on every lane every 8 blocks. 4.9% of a block, about 235 a mover |
| mover.glide | 14226 | The same with every RATE clicked every block, so all forty glide: the dearest a block of movers gets |
| mover.notes | 34213 | One PRISM lane, six notes struck apart, a vibrato on PITCH and a wave on its first point, both on EACH NOTE (audio/NoteMove.h, W100): an engine call for each note |
| mover.chord | 30004 | The same six struck at once: one call, since they move alike |
| mover.colour | 27062 | Ten lanes whose FILTER, LEVEL and PAN all swing on movers (EngineLanes::move, W100), through a COLOUR otherwise at rest: each lane's filter runs because its mover opened it. The same lanes at rest cost 5,383; FILTER alone adds 1,390 a lane, nearly all of it the filter; LEVEL and PAN add 220. So a FILTER mover on a lane whose FILTER is at 0 costs that lane about 1,390 it did not pay before, and an open filter is close to no filter but not the same samples |
| song.land | 17178 | The interrupt's half of a song change alone, plain: 11,076 B change places a word at a time (24,023 through a buffer and three memcpy, before W66). Inside stress.song |
| song.land.most | 40217 | The same at the very most: every slice map, loop fit and phrase in use and a full song row with all its changes, 26.4 KB. Every phrase comes on the line only when the new song's row lands a card on its first slot, which can give a lane another phrase there (W77; the table itself is empty on the line, the old song's cards have gone home); otherwise song.land.ground. 47,363 before the exchange went a word at a time from an odd place too (W66: the row's changes do not start on a word) |
| song.land.ground | 35875 | The same two songs with no such card in the row: the line brings the phrases its first Ground plays (W77; at the most one a lane, 23.3 KB in all), the main loop's first piece the others. A song whose first Ground plays three phrases of sixteen brings 6.9 KB less than before |
| stress.card | 153750 | The stress scene when a card that closes every lane's filter lands on a downbeat: every lane costed again, the governor's ladder and ten COLOUR patches in one block. About 232,000 (gcc 13.2) when costing a lane compiled its COLOUR five times and its engine's patch once |
| stress.replay | 161618 | The same song when a card makes every lane repeat its last bar (M18): the landing and the first steps read back from the hit ring. No dearer than the busiest step |
| stress.knobs | 186145 | The stress scene as a song that glides 16 knobs (app/SongKnobs.h) all the way: every lane's filter and six engine knobs. Worst block, a step line. The moves add about 3,000 to the same scene at rest on those settings, because two knobs move in a block and none in the two blocks before a line. With every knob set in every block it was 245,830, over the block |
| stress.pedal | 238709 | The same song once round, with a MORPH pedal sweeping 32 engine knobs on six lanes and no governor: what the block costs when nothing is given up. 305,372 when the pedal made all six patches in one block, step lines too. With the governor on, the worst block of the same scene with chords is 109% of a 520 MHz block at 1.95 cycles an instruction (128% before) |
| hold.longest | 13320 | The longest the panel holds the audio interrupt off while a song plays, in the biggest song there is (16 Grounds, 512 locks each): a kit that changes every engine lands, its old locks are cleared, UNDO takes it back. 761,298, nearly four blocks, when UNDO swapped the whole song in one hold, a byte at a time. 29,498 while the journal copied its own half under the hold too |
| hold.pedal | 21175 | The same for MORPH's pedal: it has all 32 values TEMP can hold and moves them on every pass of the main loop, while that song plays. 149,962 before (#1164: 1,819 blocks came late in a minute of it on the board, at 65% load) |
| stress.retune | 184191 | The stress scene with its six synth lanes on MODAL and every knob of all six moved at random in one block, 37 blocks apart, the governor reading the scene's own load; the interrupt's part alone. Harsher than a kit or a card; before O26 the same change cost two and a half blocks |
| screen.page | 8369441 | Not a block: one page opening, its 27 strips drawn once (gfx::Canvas::raster, the main loop): a noisy backdrop, eight knob caps, forty labels, a filled curve, a comb of columns, a figure. 26,269,049 before the fills, curves and figures went by runs instead of by pixel; every key press that opens a page waits for it (K9: 106-127 ms a world, two thirds of it here) |
| engine.compile | 1851 | The dearest `compile()` over 200 random sounds of any engine without `kDearCompile`: it runs in the audio interrupt for every lane that changes in a block. STRING was 24,484 |
| engine.compile.dear | 12178 | The same for engines marked `kDearCompile` (MODAL), which take turns, a lane a block. MODAL was 28,845 |
| sampler.voice | 5423 | Sampler (audio/Sampler.h), one hit of the stress scene's KICK_808 two semitones up (gated), the low pass sweeping 9000 -> 1200 Hz at Q 2, high-pass 60 Hz, drive 0.3; re-struck every 128 blocks on one voice so the sweep never settles (W7) |
| sampler.grit | 7997 | The same with GRIT: 8 bits, 11,025 Hz, compand 0.5, clip 0.4, drift and wow 0.3, an LFO on the cutoff (the moving path) |
| sampler.fine | 9029 | sampler.voice a fifth up: over a step of 1.2 frames a hit is read twice a sample and low-passed, so nothing folds back as a false tone |
| sampler.bend | 5552 | sampler.voice bent a semitone (W100): its pitch worked out again every block, as with the wheel or an LFO on it |
| sampler.noteon | 6496 | The four sampled lanes' note-ons in one block: makeHit (pages + a locked DECAY into a SampleHit) and start, as a step striking them all does in the interrupt (W8 #569: no voice temporary, libm results kept per sampler; 7,967 before) |
| engine.string | 3677 | String engine, PIPE (the tube tap, Hermite reads, the 40 ms burst run twice by the pick comb), one lane re-struck every 8 blocks, so the burst never ends |
| engine.prism.va | 6104 | PRISM engine (N-C1 #364), VA: SAW BASS (two polyBLEP oscillators, sub, drive, the ladder), one lane re-struck every 8 blocks |
| engine.prism.va.hicut | 6874 | PRISM, VA: SAW BASS with HI CUT 9500 Hz (three Butterworth SVF stages over the oscillators, 0.25 u), as above |
| engine.prism.va.grit | 10255 | PRISM, VA: SAW BASS through GRIT (engines/PrismGrit.h): BITS 8, RATE 220, COMPAND 1000, DRIFT, LOOP ERR and WOW 500 (CATHODE's character; the converter 0.15 u, mu-law 0.13 u at this rate), the stage out of line in ITCM, its captures in flash |
| engine.prism.pwm | 6275 | PRISM, PWM: PWM PAD (three-pulse ensemble, the SVF low-pass), as above |
| engine.prism.supersaw | 6410 | PRISM, SUPERSAW: HYPER (seven saws), as above |
| engine.prism.supersaw.stack | 5021 | PRISM, SUPERSAW with STACK 4 on the square (CATHODE's unison, VA's mixed-wave loop, 0.31 u a member), as above |
| engine.prism.wavetable | 4228 | PRISM, WAVETABLE: GLASS (integrated table, two frames read and differenced), as above |
| engine.prism.wavetable.card | 4463 | PRISM, WAVETABLE on a card bank: GLASS with BANK 0, its 64 frames of 256 in the SDRAM store (audio/WaveBanks.h; an integrated saw), as above |
| engine.prism.wavetable.card2 | 6223 | PRISM, WAVETABLE with O2 BANK: the card row plus OSC 2 on the same bank (O2 LEVEL 790, frame 0.8, a fifth up): CATHODE's bank + bank |
| engine.prism.fold | 4660 | PRISM, FOLD: FOLD PLUCK (sine-to-triangle source through a sine folder, gain capped by pitch), as above |
| engine.prism.chip | 3729 | PRISM, CHIP: CHIP ARP (25% pulse, a four-step arpeggio at about 24 steps a second), as above |
| engine.prism.additive | 7472 | PRISM, ADDITIVE: DRAWBAR (eight sine partials by the Chebyshev recurrence, 0.06 u a partial), as above |
| engine.prism.formant | 6151 | PRISM, FORMANT: CHOIR (three windowed formant sines restarted each pitch period, breath), as above |
| engine.prism.pd | 5541 | PRISM, PD: PD KEYS (CATHODE's phase distortion, lean pdTick: two steps and a 19-tap half-band a sample), as above |

## Kernel ceilings

Absolute limits on peak rows. The +3% per-PR band lets a peak creep: `seq.step` went 15,514 to 17,500 in four PRs,
each inside the band, and 26.1k to 30.5k cycles on the board (K4). `tools/qemu_kernels.py --check` fails a kernel over its
ceiling, whatever its row says. Raising a ceiling is a loosening: a note to the integrator first (who owns this table) and a
manifest file in `docs/manifest/`.

| Kernel | Ceiling | Why |
|---|---|---|
| seq.step | 16000 | The sequencer's worst block (K4: 8.9 u on the board at about 2.5 cycles per instruction). Architecture's proposal, 2026-12-21; levers: a "has locks" step flag, one event fill per step W1 (PR 557, -O2 on the interrupt's app files) took the row to 15,383 and the ceiling from 18,000 to 16,000. |
| seq.step.fill | 23024 | The FILL peak (bar's last step at Peak, thirty notes queued): count at the ceiling's adoption plus 3% W1: CI's 22,353 plus 3% (was 27,738). |
| stress.step | 170049 | The whole instrument at the step where ten notes start, prebuild on time: CI's count at adoption (170,481) plus 3% (perf audit W7; W8 and W10 must show here) W1: CI's 167,903 plus 3% (was 175,595). W-close (PR 577): CI's 165,096 plus 3% (was 172,940; W8 #569 and W11 #566 show here). |
| stress.movers | 177781 | Forty movers at work must not make a block late (180,000): count at adoption plus 3% (W100) |
| stress.step.late | 177664 | The bound the governor must assume (no prebuild): count at adoption plus 3% W1: CI's 175,296 plus 3% (was 183,132). W-close (PR 577): CI's 172,489 plus 3% (was 180,555). |
| stress.voices | 168350 | The most a full voice pool may cost once the governor has taken every rung: count at adoption plus 3% |
| stress.kit | 177943 | A kit change on the busiest step (A14), so a landing stays near the step it lands on: count at adoption plus 3% |
| stress.songkit | 177912 | A kit change written into a song lands on downbeats, so it stays near the downbeat it lands on: count at adoption plus 3% |
| stress.song | 170014 | A song that comes in on a downbeat stays near the scene's own worst step: count at adoption plus 3% (W66) |
| stress.card | 173919 | A card on every lane (a dealt song lands them on downbeats), so a landing stays near the downbeat it lands on: count at adoption plus 3% |
| stress.knobs | 205130 | As many knobs as a song can hold, all moving, on the busiest step: count at adoption plus 3% |
| stress.pedal | 266036 | A pedal's move is followed one lane a block and never on a step line: count at adoption plus 3% |
| hold.longest | 15422 | What the longest hold adds to a block has to fit beside the block's own work (shipped songs peak at 72%): count at adoption plus 3% |
| hold.pedal | 22470 | It comes at every pass, so it must fit beside any block but the very dearest: count at adoption plus 3% |
| stress.retune | 205891 | Every lane's sound changing at once on the dearest engine: count at adoption plus 3% |
| engine.compile | 1933 | One per cent of a block: ten lanes can change in one. An engine that needs more takes `kDearCompile` |
| engine.compile.dear | 13531 | Seven per cent of a block, one lane a block |
| fx.chorus | 3944 | W2 locked in (PR 564: control-rate LFO and glides, 7155 -> 3829): CI's 3,829 plus 3% |
| fx.duck | 776 | W2 locked in (PR 564: the envelope in straight pieces of 16, 1220 -> 753): 753 plus 3% |

## CI cost

Runner-minutes per merged PR (`tools/ci_minutes.py`: every run of the PR plus its push run on main, each job rounded up
to a minute). Reported, not gated; the integrator weighs streams by cost per useful signal.

| When | Median per merged PR | Sample |
|---|---:|---|
| Before the tiers (#195) | 49.5 | #102 to #109; a docs-only PR cost 46 |
| Tiers, before the merge queue | 89 | #190 #196 #198 #204 #206 #208 #209 #210 #211: docs-only #209 cost 2, small PRs 19 to 31; the C++ PRs 89 to 164, each run 6 to 9 times while rebasing to keep base = head |
| Serial queue + per-tier stale rule | 49.5 | last 20 merged before #314 (#270 to #280); worst 118 to 171 from 5 to 8 reruns; PR wall ~16 min |
| Smoke gate, main per batch (#314) | 45 | 13 PRs merged 20:22-21:20Z 2026-12-20, runs after #314 only: PR side median 39 (2-5 pushes each, ~13 a run), main batch runs 5.7 per PR; green PR run wall median 5.4 min (was ~16), no rebase reruns |

## CPU estimates per unit (not gated)

Voice units (1 u = one plain lean voice, 249 cycles/sample at 550 MHz on the board; the governor's line is 33 u at 550,
32 u at 520: the board check log in `docs/BOARD_TESTING.md`). Host estimates until K3 gives each kernel its board ratio.

| Unit | Cost | Kind | Source |
|---|---|---|---|
| Drum engine (S10, #196) | KICK 0.73, SNARE 0.98 u a voice | M7 instructions, QEMU | `cost()` fitted to it and held to it by tests/qemu/costs.cpp (within 0.15 u or 20%) |
| COLOUR stage (S10, #196) | 0 neutral; filter 0.16, its envelope 0.02, drive 0.12, bits 0.12, rate 0.06, bits under rate 0.01; everything on 0.29 u a lane | M7 instructions, QEMU | the same, within 0.1 u |
| Metal engine (S11, #132) | COWBELL 0.49, BELL 1.09 u a voice | M7 instructions, QEMU | the same |
| FM engine (N03, #152) | 0.62 u a note (BELL, BASS, PLUCK: one pair); 1.85 u for a four-note chord in one voice, about 1.25 u after shed rung 0 (one shared modulator); host callgrind 0.65 / 1.96 / 1.32 u | QEMU estimate (`engine.fm` 3,294 and `engine.fm.chord` 9,870 per block against `lean.voice1` 5,328, local arm-none-eabi-gcc 13.2), no board ratio yet | Kernels rows above; `cost()` fitted to them; `bench/engine_cost.cpp` |
| Modal engine (N04, #153) | 0.27 to 1.13 u per voice on the host (wood 0.27, marimba 0.37, conga 0.73, bell 0.98, tom 1.13); about 1.33 u by M7 instructions in the worst case (`engine.modal` re-strikes every 8 blocks, so the bend and the noise burst never stop; 6,773 per block against `lean.voice1` 5,086), a QEMU estimate until K3; `cost()` 0.48 to 1.15 as an upper bound | host and QEMU estimates, no board ratio yet | callgrind Ir of `render` per voice-sample re-struck every 16th at 140 BPM, against `lean_bench -1` (145 Ir = 1 u), `bench/engine_cost.cpp`; Kernels row above |
| String engine (N05, #154) | MUTE 0.44, PIPE 0.73 u a voice; the delay line is 8 KB of the lane's SDRAM arena | M7 instructions, QEMU | the same |
| Grain engine (N06, #155) | 0.49 to 2.56 u per voice on the presets by `cost()` (GRAVEL 0.49, STUTTER 0.86, FROST 1.69, HAZE 2.56), 4.0 u at the densest cloud with every grain an octave up and low-passed, 2.3 u shed (22,387 and 12,231 per block, CI's gcc 14) | QEMU count, and the board agrees: card K10's scene (FROST at full DENSITY on lane 1's low root, struck 16 times a second) is 1.20 u on average on both, 1.66 u in the worst block here and 1.75 u there. `cost()` says 2.0 u for that patch (3.0 u with TUNE +12) because it is a held note at note 60, which counts 1.9 u (3.0 u); a note struck again so soon sounds two to four grains, not six | Kernels rows above; `cost()` fitted to them |
| PRISM engine (N-C1 #364, N-C2 #365) | 0.81 to 1.66 u per voice by M7 instructions (GLASS 0.81, CHIP ARP 0.81, FOLD PLUCK 0.96, CHOIR 1.19, PWM PAD 1.25, DRAWBAR 1.43, SAW BASS 1.45, HYPER 1.66; ADDITIVE is about 0.95 u plus 0.06 u a partial, so 24 partials reach about 2.4 u; shed rungs in `shed()`, engines/Prism.cpp: the dearest card preset 2.69 to 1.45 u); `cost()` fitted to the rows, an upper bound within 0.07 u | QEMU estimate (Kernels rows above against `lean.voice1` 5,359, local gcc 13.2), no board ratio yet | Kernels rows above; `bench/engine_cost.cpp` |

## Effects section (P09, #212)

The stress scene (`app::makeStressProject`: seven parts sounding on every 16th, delay and reverb sends at 40) through
`FxSection::process` in the board's effects configuration: Cortex-M7 instructions per sample under QEMU
(`tests/fx/fx_cost_arm.sh`, `FX_COST_SENDS` splits it). Instructions, not cycles: K0 measured the whole section at
10.2 u on the board at 1,969 here, so scaling is about 0.0052 u per instruction until a board run gives the new ratio.

| Part | Before (main @b648eae) | After (P09) | Kind | What changed |
|---|---:|---:|---|---|
| Mix stage (faders, sanitise, sends' bookkeeping) | 271 | 198 | QEMU M7 count | part-outer passes, one compare per sanitise |
| DELAY (send bus, half-rate wrapper, two cores, return) | 681 | 417 | QEMU M7 count | doubled halfband rings, taps written out, landed smoothers read once, VMAXNM peaks |
| REVERB (send bus, half-rate wrapper, 8-line Hall, return) | 1,018 | 647 | QEMU M7 count | the same, plus FIREFORK B13 (8-line butterfly, no zero-fill, loop constants hoisted) |
| Whole section | 1,969 | 1,262 | QEMU M7 count | about 6.5 u by the K0 ratio (estimate); the board number is the next card's |

Delay models (P13, #240): one model per slot on one shared ring at full rate (`fx/FxDelay.h` kDelayModels), DIGITAL replacing
the two half-rate DelayCores. Same scene, `FX_COST_DELAY_MODEL` picks the model; board DWT per model comes with the next K run.

| Delay model | DELAY part (bus + model + return) | Whole section | Kind | CHARACTER |
|---|---:|---:|---|---|
| before: DelayCore pair, half rate | 417 | 1,262 | QEMU M7 count | - |
| DIGITAL model (default) | 196 | 1,041 | QEMU M7 count | SMEAR (a short allpass in the loop) |
| PINGPONG model | 213 | 1,058 | QEMU M7 count | CROSS (how far each repeat bounces) |
| TAPE model | 226 | 1,071 | QEMU M7 count | AGE (wow, flutter, saturation, darkening) |
| LORES model (P15) | 208 | 1,061 | QEMU M7 count | CRUSH (sample-and-hold rate and bit depth, in the loop); DIGITAL measured 198 / 1,051 in the same run |
| REVERSE model (P16) | 289 | 1,141 | QEMU M7 count | SWELL (the two heads' fade: a cut at 0, a constant swell at 1); whole-sample heads that change length only at their wrap (was 263 with float phase, which zippered when TIME moved) |
| PITCH model (P17) | 312 | 1,164 | QEMU M7 count | INTERVAL (the shifter's step per repeat: -12 -7 -5 0 +5 +7 +12 semitones; default +12); input written a window's mean delay ahead so repeats stay on TIME (was 286 without) |

Reverb models (P12, #238): HALL stays the 8-line network at half rate; PLATE and ROOM are Dattorro's figure-eight on one full-rate
ring (`fx/FxPlate.h`, Mutable fx_engine style). Reverb alone (`FX_COST_SENDS=2`, `FX_COST_REVERB_MODEL`), mix stage 195 included.

| Reverb model | REVERB part (bus + model + return) | Reverb alone, whole section | Kind | CHARACTER |
|---|---:|---:|---|---|
| HALL model | 657 | 852 | QEMU M7 count | DIFFUSE (the network's diffusers) |
| PLATE model (default since Jordan 2026-12-20) | 390 | 586 | QEMU M7 count | DIFFUSION (the input allpasses); 389 / 584 before P19 (the return gain became a member, for CLOUD) |
| ROOM model | 439 | 634 | QEMU M7 count | EARLY (early reflections' level) |
| SPRING model (P18) | 420 | 616 | QEMU M7 count | TENSION (the stretched allpasses' coefficient: how long the falling chirp is) |
| CLOUD model (P19) | 424 | 619 | QEMU M7 count | SHIMMER (the share of arm B's feedback that goes through an octave-up shifter); HALL 657 / 852 unchanged by FREEZE's input fade |

FREEZE (P19) is DECAY at its top stop (>= 11.9 s) in every model: the input fades out over 20 ms, the loop goes lossless (gain 1, damping,
modulation and the Hall's DC blocker off, CLOUD's shifter out). No cost of its own: the fade is one gain per block folded into the input's
0.5. `fx_freeze` holds each model within 1 dB over 4 s and finds no input leak above -60 dB.

Compressor (P14, #239): COMP ACTIVE at its defaults on the stress scene (`FX_COST_SENDS=0 FX_COST_COMP=1`; the mix stage, 195, subtracted).
The gain computer runs every 8 samples (FIREFORK B15: detector and sidechain filter still per sample, a^8 for the ballistics, the gain a
line between two exp2s); fully wet and landed, the dry copy and blend are skipped. `fx-comp` moves at 74 dB (same sound by the 60 dB line).

| Compressor | COMP part | Kind | What changed |
|---|---:|---|---|
| before: per-sample gain computer | 311 | QEMU M7 count | - |
| after (P14) | 148 | QEMU M7 count | control-rate gain computer, closed-form ballistics, wet fast path |
| its own kernel (#1184) | 59 | QEMU M7 count, the `fx.comp` row | one gain with MIX and MAKEUP in it, single precision, no copy. The same sound: `fx_comp` holds it 75 dB under, 90 measured |
