# Memory ledger

What each memory region of the board firmware may spend, checked on every pull request by `tools/mem_ratchet.py`
in CI's ARM job (the PR's link against its base's, same runner, same toolchain).

Who owns what: the board deputy owns the measured numbers, the build-order deputy owns the budgets, the audit
deputy owns the floors and the ratchet rules. **Loosening a number here (a larger growth, a smaller floor, a row
removed) needs its reason in the pull request.**

## Rules

For each region, `delta` is the PR's used bytes minus its base's, and `free` is region size minus used.

1. **Growth.** `delta` may not exceed the region's growth per PR.
2. **Floor, once met, holds.** If the base has at least `floor` bytes free, the PR must too.
3. **Floor not yet met is a ratchet.** If the base has less than `floor` free, the PR may not use more than
   the base (`delta <= 0`), so the region only gets better until a merge lifts it over the floor.
4. **ITCM has no free-bytes floor.** `tools/board_cost.py --itcm` picks the functions that whole songs' dearest blocks
   wait for, with and without effects, up to `gen_itcm.py`'s `--budget`, and `tools/gen_itcm.py` says what that does to each engine, World and
   effect alone; the rest of the 64 KB is free on purpose and is spent
   by raising the budget with a reason and a board row. Its gate is that the ITCM region's used bytes fit that
   budget (the default in `gen_itcm.py`, read from there), and a layout tripwire: `tools/itcm_cover.py` walks the call graph from the render
   and every per-segment entry reached through a pointer (engine rows, COLOUR) with gen_itcm's own rules, and holds the
   HOT_FIRST bytes placed in ITCM to the line below: more than 512 B under fails (a rename that left the voice in flash,
   #285 on v10: 23.7 KB to 8.3 KB). More than 512 B over is a warning: raise the line.
   A real shrink lowers the line, with the reason. The share and the hot code in flash are reported, not gated:
   cached flash is as fast for a hot loop (K0, K3B, K6C).

ITCM hot bytes placed: 11172 B

Samples' room, at least: 5076 KB

The samples and the recordings get the SDRAM that is left when all else has its own (`Card::allocate`). `tools/sample_room.py` runs the start-up in an
emulated core and fails under the line above; `--spends` says who took what. 1 MB is 12 s of mono recording, and three of the heaviest kits may be wanted
at once (4.3 MB: the one that plays, the next slot's, the waiting song's). A PR that needs the room lowers the line, with the reason in the pull request.

The numbers are bytes. SDRAM is not a link-time region: what counts there is the samples' room, above.

## Regions

<!-- tools/mem_ratchet.py reads this table: region, floor (free bytes, or -), growth per PR (bytes). -->
| Region | Floor (free bytes) | Growth per PR (bytes) | Why |
|---|---:|---:|---|
| FLASH | 20480 | 8192 | 20 KB are never spent, so that a card build links: `DBOY_BOARD_SESSION` with `DBOY_SEQ_CYCLES` needs 13.6 KB more than a player's build (counted 2026-12-26), and the other 6.4 KB are for a card's new runs: `tools/staged_build.sh` fails when 1 KB of them is left. A kernel is about 3 KB. While FLASH sits within 10 KB of the floor, a PR that adds flash trims the same in the PR unless the integrator signs off. |
| RAM_D1 | 8192 | 30720 | 8 KB floor: above it lies code (`platform/d1_code.ld`): the sound's (MODAL, STRING, METAL and GRAIN, 29 KB, which give back 11 KB of flash; DRUM, TONE, SPRING, CRUSH, AMP, ICE and the master's drive, 23 KB, which give back 11 more, and ROOM, a lane's DELAY and the movers, 15 KB, which a dear block waited for longest, `platform/d1_more.ld`), and a knob's turn with its replay (6 KB). UNDO and the knobs' marks, which run with the sound held, left it for flash. (What the internal memories hold of the packed part is the heap's again in steps of 16 KB: taking more than 8 KB out of ITCM and these together costs the samples one.) When something needs the room more, take a file out of that list; `app::Sequencer` (29 KB, the note queue; 450 B of it are THIN's: the last sixteen hits of each lane a World plays, and a cut a lane, `app/Thin.h`) and PLATE's short lines (32 KB, `fx/FxPlate.h`) are here because the interrupt waits less for them than in SDRAM. So are the rows that name each knob and its limits and what an engine, an effect and a World is (`.tables`, 12 KB with every one of them on), which flash holds packed. What the pages remember from one picture to the next (27 KB: `gfx/`, and the panel's tiles) lies at the start of the SDRAM instead (`.sdram_bss`): a page pays at most 0.1 ms a picture for it (modelled, 47 pages), and the samples 27 KB |
| DTCMRAM | 8192 | 4096 | 8 KB floor; `audio::EngineLanes` (21 KB, the patches every sounding voice reads), `fx::lane::LaneRack` (11.6 KB, what the lanes' effects remember) and the 16 KB stack are here |
| RAM_D2 | - | - | PRISM's and FM's code (`platform/d2_code.ld`): what they grow by must fit in what is left. In a build with `DBOY_DEBUG_HOOK` the debug mailbox (19.3 KB) instead |
| RAM_D3 | - | - | its first 2 KB are not cached, for transfers. The rest holds the code of COLOUR, TAPE and three Worlds (13.8 of 14 KB, `platform/d3_code.ld`). (What is copied on stands 0.7 KB over a step of 16 KB: more than that taken out of ITCM and RAM_D1 to D3 costs the samples 16 KB, and `tools/sample_room.py` fails.) Longer tails and more voices, which had an eye on both, stay in SDRAM |
| ITCMRAM | - | - | gate: used bytes fit `gen_itcm.py --budget` (rule 4) |

SDRAM spends (their sum is gated, by the samples' room; the heap never frees and is sealed after start-up, `memory/SdramHeap.h`, so each is taken once at boot): PRISM's card banks (audio::WaveBanks, #368): 24 slots × 32 KB (64 frames × 257 int16 = 32,896 B a slot), with its directory and names 794,860 B (`main.cpp` holds it); taken only when the card has `/FOLLY/PACKS/PRISM/BANKS.NPK`, before the samples' share is sized. Audio reads a slot only through a live Ref (even generation, id set after the bank is fully written). The song that waits for its bar line, then the one that left (`Transport::song.other`, `app/SongSwap.h`): one `Project`, 167,304 B (sizeof), taken in main() with the staged kit. The lines of the lanes' own effects (`cap::kLaneFxRunning` of `cap::kFxLineBytes`): 12 x 128 KB = 1,572,864 B, taken in `FxSection::init`, before the samples' share is sized, whether or not a song uses them. The sound pages read (fx/lane/LaneScope.h, #1241): 2,048 int16 for each of ten lanes and the mix, 45,056 B, taken in FxSection::init; written only while a page asks. What FX keeps of the steps' locks of the effects it passes, and SOUNDS' TYPE of the lane's own engine (`app/HeldLocks.h`, one for both): as many as sixteen full Grounds hold, 65,536 B in the Ui. What is unpacked at start-up (`memory/Packed.h`), 1 MB at the end: texts, tables, the pages' and panel's code, and 58 KB that stay there after they are copied to ITCM.

## Screens

The bus cost of the worst frame of each view **while playing**, in tiles (32 x 20 px): the board's `Lcd::present()` sends each
changed tile as the window around what changed in it, so a frame costs its pixels sent plus 24 a window (the window's set-up), over 664
(a whole tile, so a whole tile still counts 1); the test also prints how many tiles changed. Counted by the board's own presenter on the host's fake bus (`tests/app/test_screen_budget.cpp`: two bars at 30 frames a second; the frame of a key press is exempt; the
FILTER row turns an encoder every frame). Design L19 sets the direction: about 60 tiles a frame during play, no idle
animation. **Budgets ratchet down only**: lower a row when a change beats it (the test prints the new number); raising
one takes a reason in the pull request.

<!-- tests/app/test_screen_budget.cpp reads this table: view, budget (the worst frame's bus cost, in tiles). -->
| View | Budget (tiles) | Today |
|---|---:|---|
| PLAY playhead | 92 | every lane's swatch and the hit it plays light and fade together, a flare runs over the embers, every frame; mean 34 (22 ms the dearest picture, estimated); one tick per lane on its own track, the lane pill's lit lane marks and the BAR capsule's beat |
| HOME ALL FILTER | 109 | the demo with ALL FILTER turning: its band lies over every row |
| HOME DELAY | 70 | the demo with DELAY turning on a lane of many hits: three echoes a hit |
| HOME lanes | 229 | four lanes go in and out of a World on HOME, once a bar |
| WORLD list | 166 | the list of Worlds under a turning hand |
| PLAY worlds | 59 | swatches and embers as PLAY playhead, mean 22; the demo with every lane on: a mark a hit on the lanes the worlds play |
| PLAY TEMP | 91 | the demo with TEMP held and let go: ferns of ice grow beside the knobs and melt, 5 tiles a picture at the mean, 64 at the worst without them |
| NEXT lanes | 132 | three lanes muted and asked back, once a bar, on the demo: the footer's NEXT comes, burns down a beat at a time (14 tiles in the row at most) and goes; the worst is the bar line at which the mutes land and HOME's three rows dim, 134 before there was a NEXT; mean 22 |
| NEXT ground | 44 | a Ground queued on the demo: NEXT counts its bars, and the Ground lands |
| HOUSE new song | 50 | STEPS, a house (its terms, #1690: a mean of 24 or less, no frame over 61): the light round a lantern comes on as one before it goes out; the playhead alone is 10 to 20; mean 20 |
| HOUSE demo | 42 | the same on the demo, the next bar coming in included; mean 18 |
| HOUSE full | 58 | every lane plays every step, 64 of them in the open room, with chords: ten windows and a light at each step; mean 24 |
| HOUSE stairs | 52 | the same with an arpeggio of three octaves and SLIDE in the open room; mean 22 |
| HOUSE short | 51 | the same on a lane of eleven steps: the other lanes' windows move on behind an edge each time it begins again; mean 23 |
| HOUSE slices | 46 | a sample that plays its slices by itself (SYNC), and hits of its own over it, their light a quarter of a second long; mean 20 |
| HOUSE notes | 50 | NOTES: the same room under a keyboard; the notes that sound are named beside it |
| HOUSE phrase | 62 | a lane that a phrase plays: ratchets side by side, each lit at its own time; mean 24 |
| HOUSE lanes | 299 | the hand goes from lane to lane, two a second: the rooms close and open, a frame each (14 ms, estimated); mean 34 |
| FILTER turn | 233 | PRISM's FILTER page while CUTOFF turns and the lane plays: the northern lights stand on the curve, so every ray it moves is redrawn (while turning only; under 33 ms a picture by estimate since #1568) |
| MIX pump | 11 | nine lanes ducked by the kick: their faders drop at each of its hits and ride back up |
| COLOUR hits | 153 | the surface swells and every hit rolls through it, the light on the floor and its repeats beat with it (gfx/pages/ColourPicture.cpp): about 24 ms a picture, 27 at the most with its knobs up and 37 with DELAY and REVERB full too (the Lcd ends it in the next picture), by estimate (emulated M7, K9's send time) |
| MIX theatre | 185 | MIX itself: ten lanes struck twice a second, the one in front with DELAY and REVERB at half, a harder case than a song (three filmed ones are under it); mean 123 |
| MIX scope | 164 | SCOPE: the lane's last two bars as land, DELAY and REVERB at half, struck twice a second, and its wave across the water in front (gfx/scenes/Scope.cpp); mean 121 |
| MIX filter | 147 | the mix's filter as a wave that comes in, while its knob turns (gfx/pages/MixPage.cpp) |
| MIX eq | 158 | EQ's fountains, all ten lanes struck at once twice a second as loud as the limiter lets a mix be, while its knobs turn; a loud Starter with every knob up takes less (gfx/scenes/Fountains.cpp) |
| MIX comp | 84 | COMP's cider press, every lane struck twice a second: the plate, the apples and the jar move with what it takes away (gfx/scenes/CiderPress.cpp) |
| MIX pump page | 184 | PUMP's sunflowers, nine of them bowing twice a second (gfx/scenes/SunField.cpp) |
| MIX delay | 211 | DELAY's lake, as on FX, the keeper's lantern on its way up, with FEEDBACK near its end: six boats in view where three were |
| MIX reverb | 161 | REVERB's fjord, as on FX |
| FX delay | 92 | a lane's DELAY: the lake as on MIX, half as busy: one lane's echoes, whole boats (gfx/pages/SlotPage.cpp) |
| FX room | 183 | ROOM's shores, all out of the mist and lit by every hit; a glide from one preset to another costs up to 270 for five pictures |
| FX chorus | 88 | CHORUS's sea, two shoals after the turtle |
| FX crush | 96 | CRUSH's television: the game on its screen goes by, 39 at the mean (gfx/scenes/Television.cpp) |
| FX phaser | 155 | PHASER's lavender: the clouds on their sweep and their shade over the field. The row was 40 while the test never told the sweep; told, that drawing took 204 (gfx/scenes/Lavender.cpp) |
| FX stutter | 160 | STUTTER's gramophone: the record turns, and its petals with it (gfx/scenes/Orchard.cpp) |
| FX resonator | 185 | RESONATOR's bottles, their light on the table and the curtain (gfx/scenes/WindowSill.cpp) |
| FX bad line | 263 | BAD LINE's wharf: driving snow over the whole picture, 169 at the mean. Card K14 drew it in 28 ms at most (gfx/scenes/Wharf.cpp) |
| FX bad line, TEMP | 246 | the wharf with TEMP held and let go: the ferns cost 13 tiles a picture at the mean, 244 at the worst without them (the snow falls otherwise than in the row above, so the two are not to be compared) |
| FX ice | 129 | ICE's ship: the cracks and the light that runs along them (gfx/scenes/IceShip.cpp) |
| FX lamp | 210 | LAMP's lens going round once in a second, and its light on the room (gfx/scenes/LampRoom.cpp) |
| FX crease | 192 | CREASE's cliff folding with every hit (gfx/scenes/FoldCliff.cpp) |
| FX singer | 183 | SINGER's window: four singers and their mouths, and Fern (gfx/scenes/Chapel.cpp) |
| FX comb | 49 | CHORUS on COMB: the row of sea grass (gfx/pages/FxScene.cpp) |
| FX amp | 124 | AMP's forge: the fire goes with the lane, the smith strikes on a hit (gfx/scenes) |
| FX empty | 140 | an empty place: the lane's own sound as one hill (gfx/pages/FxPicture.cpp) |
| PRISM osc | 79 | the northern lights (gfx/PrismFace): the fox runs under them while the lane sounds, and the rays over it leap as loud as the note |
| PRISM osc 2 | 75 | the wave and the foot of the lights on it swell with each note, and one wave melts into the next (gfx/PrismFace) |
| PRISM voice | 30 | the strings on the keyboard swing while the note is loud, their lights with them |
| PRISM filter | 177 | the northern lights stand on the curve and move with it while the envelope falls; ENV's flag blows out on the hit |
| PRISM amp | 8 | a bead on the envelope |
| PRISM filter 2 | 198 | two curves move while the envelope falls and the lights with them (L19 aim ~60: over; under 33 ms a picture by estimate) |
| PRISM grit | 77 | as PRISM osc 2 |
| DRUM excite | 112 | the rain garden (gfx/scenes): a drop falls from a leaf into each pond and a bright ring runs out, one for every hit still on its way; the frogs leap, call and blink |
| DRUM body | 112 | as DRUM excite |
| DRUM more | 75 | the two layers' waves swell with each hit (gfx/HitFace.cpp) |
| MODAL body | 132 | the autumn pond (gfx/scenes): the mallet falls, six rings light one after another and dim each over its own decay, the koi leaps and swims back |
| FM excite | 57 | the tank (gfx/scenes/Aquarium): two jellyfish and the chord's small ones open and close, a hit lifts them and shakes their hems, fish go round the reef, two cats watch |
| METAL body | 149 | the porch in the snow (gfx/scenes): the hit swings the chimes in turn, two lanterns light the air round them over their DECAY, two banks of mist drift, the hare crosses now and then |
| GRAIN cloud | 61 | the field (gfx/scenes): rain falls into the wheat, a gust bows one clump after another, crows glide over; with SCAN up the clouds drift too |
| BOW hand | 121 | the window next door: she bows with every note, and the curtain breathes (gfx/scenes/NextDoor.cpp) |
| BOW bright | 308 | the same while a hand turns BRIGHT: the lamp's light goes over the room and the wall; 76 at the mean |
| STRING body | 72 | the washing line (gfx/scenes) swings with all that hangs on it while DECAY rings, and the bird hops on it |
| WORLD fireflies | 34 | the BAR capsule's beat; the clusters' glows step as they near a flash (8 sizes) and a flash dies down in 4 steps in its lane's colour; the moon steps 16 phases a cycle; over a static backdrop (0 tiles) |
| WORLD sandpile | 115 | the hopper slides to the marked heap and its grain falls; every grain the dam holds pulls the rope round the pile tighter, all of it in one picture (mean 11), and the release drops it; a wave throws a grain to each neighbour, slumps and lights the heaps it crossed; the lizard follows the hopper; the sun glides over |
| SAMPLER sample | 91 | a light runs along the sample's rocks where it reads and fades behind it, Fern runs from stake to stake, the surf comes in (gfx/scenes/Beach) |
| SAMPLER loop | 61 | the wave swells with each hit and a light goes round the loop at its own pace (gfx/pages/Sound.cpp) |
| SAMPLER slice | 95 | the pieces lie on the water and bob, the one that plays lights up and a light goes over it (gfx/pages/Slices.cpp) |
| SAMPLER filter | 171 | the same beach at the edge of the water: the filter's curve is a wave as wide as the page and moves all the time, the surf, the fire and the kite with it (wide on purpose: the wave is the picture; about 29 ms at 0.15 ms a tile) |
| SONG roll | 46 | the sheet being played: its bar crosses, its worlds punch their holes, and it turns a bar |
| SOUNDS trial | 28 | the ring round the sound on trial opens with each note it plays; the field stays (mean 8); its record turns beside it |
| SOUNDS turn | 125 | a hand on BRIGHT and LENGTH, four clicks a second: a click changes the sleeve, the name and the trail once (mean 18); what a click costs is how much of the two sleeves and names differs, so the row follows the shelf (#1466) |
| MOD movers | 201 | four balloons at work, each going the whole of its reach, the picked one's streamer, light on the ice and cats |
| MOD one mover | 57 | the mover opened: its balloon, and the bar as a line with a light going along it |
| MOD mix movers | 243 | the same four in gold, for the whole mix: WIDTH's sides going out and in, a ring round REVERB's |
| HARMONY keys | 64 | the jetty (#1923): the firefly goes along the deck, a tile or two a picture; at a change the boat that sounds, its lanterns, its bass lamp's glow and its boat's lit rail, from stern to bow (seven tiles more than 57, since the page was painted), the shelf's name and the bar counter do, once (mean 3.5; the Ground is as long as its eight chords) |
| WORLD ringing | 30 | a row slides the row mark on the pinned lead and the struck bell swings mouth up with sound rings beside it; the postie walks the treble's path; the lead itself is static |
| WORLD loom | 157 | the shuttle flies across in half a step laying the weft, over a warp that never changes (mean 25); the worst is the bar's wind-on, which winds the cloth down over a beat (L19 aim ~60: over) |
| WORLD aftershock | 47 | four balls bounce along the chalkboard (mean 45 by film, 16 here), each landing throws chalk; the newest roll's dotted path dims as its ball flies it |
| WORLD constellation | 44 | the line glides across a fixed sky; the stars it crosses flare and fade, and the last six are joined |
| WORLD tombola | 42 | the beads (MISCHIEF 40: the crane knocks one sideways), the gravity arrow (a click at a time), the struck wall's sparks; the hexagon is fixed |
| WORLD traffic | 91 | fourteen cars glide with a smear behind each, so every frame redraws each where it was and is; a car, its line and its flag light as it sounds (L19 aim ~60: over; 2 are Fern running by the sheep) |
| WORLD owls | 79 | S28 Night Owls: a mouse runs along the beam for whose turn it is, an owl leans in and its scarf lights as it sings, a loud hit drifts off as breath (mean 9); the worst is a turn changing hands, all four looking round at once (L19 aim ~60: over) |
| WORLD owls wait | 95 | the same while a hand turns WAIT, a click every half second: the evening in the door goes by in eight pictures an hour (mean 16) |
| WORLD switchyard | 139 | S33 Depot Cat: the tram whose beat plays rolls out of its door and back with its lamp lit, over a depot that never changes (mean 25); the worst is the bar line at which trams swap doors, up to six moving at once (L19 aim ~60: over) |

## Kernels

Instructions per audio block (`I2S_BLOCK_SIZE` frames) per kernel on the Cortex-M7 as QEMU runs it
(`tools/qemu_kernels.py`: mps2-an500, `-icount`, the firmware's own objects and flags). Deterministic, so gated exactly:
**a change that moves a kernel more than 3% against main, past 3% of its row, fails**, up or down (write the row in that PR: a row that lags stops gating), and so does the change that takes one more than 10% off its row, however small its step. A smaller step prints and is not written: two changes that each move one total by a little then never conflict here.
**A row is a gate, not the measurement:** what a kernel costs today is the count the ARM job prints for main. Instructions, not cycles: the board deputy's
DWT runs give the per-kernel ratio to cost units. A kernel without a row fails until its row is added, and so does an engine or world in the registries that no row measures. The rows are CI's
numbers (the ARM job's apt toolchain on ubuntu-26.04); another arm-none-eabi-gcc counts a few percent differently.

Toolchain: `arm-none-eabi-gcc (15:14.2.rel1-1) 14.2.1 20241119`

<!-- tools/qemu_kernels.py reads the Toolchain line above and this table: kernel, instructions per block. -->
| Kernel | Instructions per block | What runs |
|---|---:|---|
| fx.reverb | 4614 | PLATE, size 0.7, 2.5 s, from a mono bus. Instructions are the small part of it on the board: the ring's cache lines are most, which is why the short lines sit in RAM_D1 |
| fx.reverb.size | 6215 | The same with SIZE turned end to end without a pause: a line always on its way to its new length |
| fx.duck | 765 | One ducked fader, a start in every block |
| fx.pump | 1756 | PUMP with FOLLOW up: the dip worked out from the source's own sound, and one ducked fader |
| fx.punch | 2355 | PUNCH on the mix: COLOUR's filter in stereo, a low pass half way down (about 0.4 u; 0 at the centre) |
| fx.punch.rec | 1181 | PUNCH holding REPEAT at the centre: it records the mix into its int16 ring (about 0.17 u) |
| fx.punch.repeat | 1559 | REPEAT looping a sixteenth: one int16 head and the seam's crossfade (about 0.25 u) |
| fx.punch.stop | 3772 | PUNCH's TAPE stopping over a half note (fx/FxTape.h): the mix recorded, one stereo head read between four samples, the brake (about 0.47 u; next to nothing at the centre) |
| fx.punch.wobble | 3765 | TAPE wobbling, the knob at its end: the same head, moved by a wow and a flutter worked out once a block |
| fx.limit | 697 | The master limiter (fx/FxLimit.h) on a mix under its knee: MAIN's gain and the meters, as every block pays |
| fx.limit.work | 2059 | The same turning a loud mix down: the envelope and its gain on every sample (about 0.15 u more) |
| fx.delay | 3317 | DELAY, 375 ms, feedback 0.45, its line in int16 (half the SDRAM lines), read a block at a time (fx/ReadLine.h) |
| fx.chorus | 2681 | CHORUS: LFO, glides and tone at control rate, 16 samples |
| fx.tone | 1091 | FxTone: the mix's LOW, MID and HIGH off their 0, stereo; nothing at 0 |
| fx.lane.none | 280 | the bench itself and a chain with nothing in it: its copy of the input, and the pool's look for a line to clear (a lane with empty slots is not called at all once they are wired) |
| fx.lane.delay | 2993 | DELAY, DIGITAL, an eighth dotted, WET at a half: one mono int16 line, with the lane's host (the dry kept, WET, the watch for silence) |
| fx.lane.delay.tape | 3508 | the same on TAPE: wow, flutter and the soft clip in the loop |
| fx.lane.delay.lores | 3476 | the same on LORES: held samples and steps in the loop |
| fx.lane.room | 4122 | ROOM at half the rate: three diffusers, four lines through a Hadamard, two diffusers in the loop |
| fx.lane.chorus | 2758 | CHORUS: one line read at two moving points, FEEDBACK and TONE |
| fx.lane.chorus.flanger | 2713 | the same on FLANGER |
| fx.lane.chorus.comb | 3666 | the same on COMB: one line in tune, its FEEDBACK evened to the loudness of what came in |
| fx.lane.bad_line | 4365 | BAD LINE: eight bands, each lost, stuck or let through a piece at a time, playing with the bar |
| fx.lane.ice | 4268 | ICE: a row of 88 all-passes at a quarter of the rate, and its echo |
| fx.lane.lamp | 5103 | LAMP: the high part from the lens and the low from the drum under it, both turning, SPEED on its way |
| fx.lane.crease | 4899 | CREASE: the folds, each note unfolding them, and its loudness kept |
| fx.lane.crease.half | 5792 | the same on HALF, an octave down |
| fx.lane.singer | 6408 | SINGER: the lane and four voices through three formants, at half the rate |
| fx.lane.crush | 2491 | CRUSH in stereo: held samples, steps that follow the lane's level, TONE, loudness kept |
| fx.lane.phaser | 4846 | PHASER in stereo: six all-passes a side at a corner that glides over the block, FEEDBACK, TONE |
| fx.lane.stutter | 3364 | STUTTER in stereo while a catch repeats |
| fx.lane.resonator | 5031 | RESONATOR: four strings on a chord of the song's key, TRIAD, all standing still. With movers on NOTE and TONE about 8,000 |
| fx.lane.resonator.pipes | 5031 | the same, PIPES |
| fx.lane.clear | 461 | a line that held an old sound, 2 KB of it cleared a block, 64 blocks for a whole one |
| fx.lane.asleep | 553 | AMP, DELAY and ROOM on a lane that has been silent for longer than their tails: all three sleep, and what is left is the bench (about 280) and a look at each slot |
| fx.lane.listens | 2933 | STUTTER between two catches, where it spends most of its time: it keeps what the lane plays, and lets it through |
| fx.lane.amp | 8808 | AMP on CLEAN, WET at a half: the amp a part had, lent to a slot, its level listened to and evened |
| fx.lane.amp.lite | 5935 | the same as the load control steps it down (fx/AmpLite.h) |
| fx.lane.amp.crunch | 10787 | the same on CRUNCH |
| fx.lane.amp.lead | 11953 | the same on LEAD |
| fx.lane.amp.bass | 12086 | BASS: the dearest model, and about 850 of it turn the lane's own sound as the amp turns it (#1327). CRUNCH and LEAD do the same; CLEAN and LITE don't |
| fx.lane.three | 8518 | CRUSH, DELAY and ROOM in a row on one lane, the fullest a lane gets of these |
| fx.lane.three.moved | 12646 | the same with all four movers of a lane on them: each effect takes new values every block |
| fx.scope | 4787 | what a page that draws the sound adds to a block while it is open: ten lanes and the mix at half the rate, mono, with their loudness (#1241). Unasked it is a compare |
| fx.strip | 1600 | a lane's LOW, MID, HIGH and COMP, all four off their 0, in stereo, with the bench's copy (#1186): one loop. A lane with all at 0 is not called |
| fx.strip.cut | 1220 | a lane's LOW CUT alone, stereo, with the bench's copy (fx/LowCut.h; the mix's LOW CUT is the same) |
| fx.strip.wide | 598 | a lane's WIDTH alone, with the bench's copy |
| fx.grit | 2296 | the mix's DRIVE, BITS and RATE, all three up (#1242). At 0 it is a compare |
| fx.comp | 1902 | COMP, -18 dB, 4:1: one gain every 8 samples with MIX and MAKEUP in it |
| fx.amp | 8503 | FxAmp, crunch, drive 0.5 |
| fx.amp.first | 13998 | AMP's first block after a reset or a change of model |
| fx.amp.turn | 16026 | The same amp with every knob moved at once, as a sound that brings its amp does: the refresh, then the 10 ms glide of the cab, tones worked out every eighth sample; worst block |
| fx.amp.lite | 4576 | AMP, crunch, drive 0.5, stepped to LITE by the governor (fx/AmpLite.h) |
| pool.tailrung | 24152 | The governor's tail rung (audio/VoicePool.h endQuiet) at a full pool of 24 KICK voices under -40 dB, worst block: ranking them, and two ended through the steal fade. Without the rung the block renders all 24, about 93,000 |
| engine.drum.snare | 3486 | Drum, SNARE (tone + band noise), one voice re-struck every 64 blocks, two 16-sample segments per block |
| engine.drum.kick | 2589 | Drum, KICK (two tones), as above |
| colour.busy | 1860 | COLOUR on a mono lane: filter + envelope + drive |
| colour.drift | 2383 | COLOUR busy as above with DRIFT at full: a drifted hit every 8 blocks (three draws, the level ramp on the lane sum, the tone moving the cutoff) |
| colour.locks | 1896 | A step's COLOUR locks taking hold on ten lanes in one block: FILTER and PAN move on each. About 230 instructions a lane; a lock on PAN or LEVEL alone makes no libm call. The most a step can ask (five libm values on every lane) is about five times this |
| world.fireflies | 5054 | Fireflies, Flams preset, 8 flies: one tick (a tick falls in at most one block) |
| world.transport | 208 | Transport (world zero, plain steps), ENERGY 64: one tick |
| world.aftershock | 394 | Aftershock, Seismic preset, a shock every beat (all rolls live): one tick |
| world.sandpile | 299 | Sandpile, Scree preset (7 x 7, scattered, a release every 2 bars): one tick, the mean, with the release's plan counted ahead |
| world.sandpile.release | 1538 | Sandpile's worst tick: the 120-cell avalanche from its grain to the downbeat, the plan counted ahead kPlanWaves waves a tick, then its nine hits |
| world.owls | 419 | Owls, Parliament preset (four awake, ROWDY) over a lane that hits every 16th: twenty hits kept and each said twice, over the tick where your turn ends: one tick, the mean |
| world.owls.worst | 6385 | that run's dearest tick: your two bars are over, and what each owl will say is made |
| world.loom | 452 | Loom, satin 8 three up, Mischief 64 (a thread-error draw a warp a pick): one tick, the mean |
| world.loom.pick | 1578 | that run's worst tick: a pick's 16th (eight ranks of the draft, eight error draws, the float counters, the first warps the shuttle crosses) |
| world.constellation | 226 | Constellation, Zodiac preset (a beat a sector): one tick, the mean (a step's stars are looked at on its first tick) |
| world.constellation.step | 965 | Constellation's worst tick: two beats a sector and LIMIT full, the step that reads the widest sector's stars and the next one's for TENSION |
| world.ringing | 204 | Ringing, Wedding preset (Stedman Triples on eight, 16th triplets), Mischief 127 (calls and clips drawn), a conducting hit every beat: one tick, the mean |
| world.tombola | 4778 | Tombola, Rattle's knobs with all eight beads (every pair checked, none settling): one tick, the mean |
| world.tombola.worst | 6926 | that run's dearest tick |
| world.traffic | 279 | Traffic, Rush Hour preset (14 cars, LIMIT 5, 64 cells, 4 flags), Mischief 0: one tick, the mean (a model step every 24th tick, passes sounded on theirs) |
| world.traffic.step | 6573 | Traffic, worst tick: the step tick with the most cars (24, LIMIT 5, 64 cells, 4 flags) and Mischief 64 braking: the four rules, every flag pass placed and spaced, the readings |
| world.switchyard | 169 | Switchyard (`worlds/Switchyard.h`), SHUNT and TURNED all the way up: one tick, the mean. It has no hits: it says which beat the clock's step plays |
| world.switchyard.turned | 5756 | As above with SHUNT turned on every beat line, the dearest tick: a round's pairs are drawn and held against the orders before |
| seq.worlds | 1553 | Sequencer::process on DEMO's steps with Fireflies (FLAMS) on A and Sandpile (SCREE) on B, four lanes on each through every COMBINE, B hearing a fly lane: the mean (a world tick every ~8 blocks; the worlds' own ticks included) |
| seq.worlds.worst | 9620 | that run's dearest block: up to five World ticks, two that place hits (app/WorldSlots.h), and never a step's; the step's block (seq.step.fill) stays the dearer |
| engine.metal | 4156 | Metal engine, CYMBAL (the 808 cluster, both bands, high-pass), one lane re-struck every 8 blocks |
| engine.metal.bend | 4610 | As above with the pitch moving every block (`ModIn::bend`): six increments worked out again |
| resolver.idle | 1345 | Resolver: one block's recompose, nothing moved and nobody telling it so: ten sounds' heads compared, and two sounds whole with their movers and effects (Resolver::kLooks). With a main loop that watches, a block does none of it |
| resolver.note | 1616 | Resolver: the sound the main loop named compared and its knob taken, then a note's eight locks resolved over eff |
| engine.fm | 2406 | FM engine, BELL (one carrier + modulator pair), one lane re-struck every 8 blocks |
| engine.fm.chord | 7163 | FM engine, CHORD (MIN7: four pairs in one voice), as above |
| engine.fm.chord.bend | 7612 | As above with the pitch moving every block (`ModIn::bend`): four pairs' increments and band limits. DRUM, PRISM and GRAIN work out their pitch at control rate anyway, so their own rows hold it |
| engine.bow | 3724 | Bow engine, CELLO (two delay lines with the bow between them, coefficients twice a block), one lane re-struck every 8 blocks |
| engine.bow.start | 6345 | As above, every block a note from silence, the lowest the lines hold: seven lanes that start together pay it seven times |
| engine.grain | 20852 | Grain engine, eight grains an octave up (Hermite, spans copied from SDRAM), one lane re-struck every 8 blocks |
| engine.grain.shed | 11890 | As above after both shed rungs (straight-line reads; the overlap was already falling) |
| engine.modal | 6047 | Modal engine, TOM (twelve membrane modes, the bend always moving), one lane re-struck every 8 blocks |
| engine.modal.bend | 5937 | Modal engine, BELL with the pitch moving every block (`ModIn::bend`): every mode's coefficients, as engine.modal's own fall does |
| seq.block | 375 | Sequencer alone (null sink), the stress scene (`app::makeStressProject`) playing: the mean over 1,024 blocks |
| seq.step | 16466 | Sequencer's worst block in the same run: a step where ten lanes read their step, place and queue their notes. The scene locks every even step, and QEMU models no SDRAM misses: the board's `seq_worst` `stepRead` measures what skipping the search on unlocked steps (`Ground::locked`) gives |
| seq.step.fill | 27554 | The same scene with FILL held from PLAY (app/Energy.h): the worst block is the bar's last step at Peak, where all ten lanes accent and roll (three hits each, thirty notes queued) and each step holds locks |
| seq.step.fill.scale | 27950 | seq.step.fill's scene with a SCALE on (E MINOR): the six synth lanes' own notes are each pulled to the scale as they start, by table (app/Lens.h): about 550 instructions a step more than with SCALE OFF. The row is here so a change to how notes are stored (#1935) shows its cost with a scale, which seq.step.fill never sees |
| seq.step.fill.chord | 30661 | seq.step.fill's scene with a SCALE on and every lane on FOLLOWS CHORD away from home: each note written as a tone of its step's chord, then every chord moved a fourth, so all thirty notes are given their job under another chord (app/Lens.h jobOf, doJob), the dearest a stored note is to read: about 300 instructions a lane's step over seq.step.fill. At home, under the chord it was written over, a note is itself and costs what seq.step.fill.scale's do (#1935) |
| seq.step.thin | 20608 | seq.step's scene with THIN at half on ten lanes of 64 written steps, four bars (app/Thin.h), PLAY's own block counted. The worst is a step, whose hits are each weighed against their lane's cut; the cuts (about 6,000 each) fall in blocks of their own, one a block |
| seq.step.fill.thin | 29999 | The same with FILL held. Dearer with a SCALE on and every lane on FOLLOWS CHORD (seq.step.fill.chord's scene): 33,551 at 10%, counted 2026-12-26, no row |
| seq.step.ride | 18148 | seq.step's scene with all ten lanes aboard SWITCHYARD: the worst block, where each lane asks the World for its step first (+1,865) |
| seq.step.ride.fill | 26014 | seq.step.fill's scene with all ten lanes aboard: the worst block |
| seq.ride.again | 26668 | A door held a little after a step's line, all ten lanes aboard: what the line had queued goes, and the step is played again in the key's own block. Once a key, never in the block of a step |
| stress.step | 144547 | The whole instrument on the same scene: its worst block in 600, the step where ten notes start (sampler hits, locked patches, voices, effects), with the main loop's `prebuild` before every block: the best case |
| stress.first | 154863 | The first block a fresh instrument renders on the same scene, PLAY down, no warm-up: the step's ten starts with nothing built by an earlier block. What an engine builds on its first note lands only here |
| stress.mix | 150816 | The full mix from PLAY with an amp, the chorus, the reverb and COMP on, the load of the block before and the cycle counter fed as on the board: worst of two seconds, the block where every effect wakes included. Without the block made ahead, one is late from about 180,000 (93%, K9) |
| stress.mix.movers | 155658 | stress.mix with the mix's own four movers on FILTER, LOW, MID and HIGH, the dearest it has. The same block takes 150,756 with the movers worked out in it, 3,679 more than stress.mix's 147,077, most of it the filter and the EQ that are flat without them. They wait for the block after the notes (`MoverHost::wait`), and the start limiter spends the room on one more of the step's ten notes |
| stress.movers | 165981 | stress.mix with the most movers there can be: four at work on every lane, a filter sweep, a sweep of the reverb send, a pan and a vibrato each. They add about 30,000 at the worst block. Under 180,000 because a note that waits for room waits until a given-up effect is gone (`kStartWait`, 16 blocks) |
| stress.step.late | 142741 | The same as stress.step with no prebuild: every locked patch built in the interrupt. **The bound the governor must assume**: a pass of the main loop under a redraw (52-80 ms) can outlast a 16th |
| stress.rest | 18938 | That instrument after STOP, rung out, its four sampled lanes silent: what a block costs before any sound. A silent lane is not mixed (22,356 when it was) |
| stress.wires | 144448 | stress.step.late with every cable at work: led by a MIDI clock, ten lanes sending, THRU passing on a wheel, each message sent remembered in case OUT goes into IN |
| stress.voices | 114263 | 24 held voices, the whole pool, three lanes of chords, with the ladder at its bottom: worst block |
| stress.kit | 116865 | The stress scene when a kit lands on its dearest line, six lanes changing engine: the governor's ladder and every moved sound's patch. No dearer than the line without it: the line starts the notes, the block after it sets up the new sounds |
| stress.songkit | 154640 | The stress scene when the song itself changes the kit on a slot's downbeat (six lanes changing engine, a card on every lane's COLOUR): the player's own sounds put away, then the landing of stress.kit |
| stress.song | 138530 | The stress scene when another song comes in on a downbeat and plays its row (app/SongSwap.h): six lanes change engine, the sounds, the effects and the Ground change places, a card lands on the new song's first step. No slices, loops or phrases in use |
| rec.round | 2702 | The recorder while a take in bars goes round in place of the song (audio/Recorder.h): the meter and the take, a sample at a time. Only on the REC page, with a take done and not kept. About 1% of a block |
| mover.waves | 3930 | A mover's waves (audio/MoverWave.h): forty of them, four on each of ten lanes, all seven waves, half WITH SONG and half runs from a note, each smoothed. 2.0% of a block; a mover at DEPTH 0 is not asked |
| mover.lanes | 11576 | Forty movers as a song plays them (audio/Movers.h): ten lanes of two waves, a World and VEL on four targets, a hit on every lane every 8 blocks. 4.9% of a block, about 235 a mover |
| mover.hits | 11260 | The same with all forty on other lanes' hits, each falling over a beat and with GLIDE |
| mover.glide | 14007 | The same with every RATE clicked every block, so all forty glide: the dearest a block of movers gets |
| mover.notes | 25421 | One PRISM lane, six notes struck apart, a vibrato on PITCH and a wave on its first point, both on EACH NOTE (audio/NoteMove.h): an engine call for each note |
| mover.chord | 23479 | The same six struck at once: one call, since they move alike |
| lane.slide | 24875 | Those six with no mover, each on a glide of its own that never ends (SLIDE, #1484): an engine call for each note |
| mover.colour | 27723 | Ten lanes whose FILTER, LEVEL and PAN all swing on movers (EngineLanes::move), through a COLOUR otherwise at rest (5,383 without). FILTER adds 1,730 a lane, nearly all of it the filter that its mover opens; LEVEL and PAN add 220 |
| song.land | 9867 | The interrupt's half of a song change alone, plain: what the new song's first Ground has, 5 KB or so, changes places a word at a time. Inside stress.song |
| song.land.most | 39732 | The same at the very most: every slice map, loop fit and phrase in use and every step and lock a Ground can hold, a full song row with all its changes, 26.4 KB. Every phrase comes on the line only when the new song's row lands a card on its first slot, which can give a lane another phrase there; otherwise song.land.ground |
| song.land.ground | 27635 | The same two songs with no such card in the row: the line brings the phrases its first Ground plays (at the most one a lane), the main loop's first piece the others |
| stress.card | 140835 | The stress scene when a card that closes every lane's filter lands on a downbeat: every lane costed again, the governor's ladder and ten COLOUR patches in one block |
| stress.replay | 149318 | The same song when a card makes every lane repeat its last bar: the landing and the first steps read back from the hit ring. No dearer than the busiest step |
| stress.knobs | 174440 | The stress scene as a song that glides 16 knobs (app/SongKnobs.h) all the way: every lane's filter and six engine knobs. Worst block, a step line. The moves add about 3,000, because two knobs move in a block and none in the two blocks before a line |
| stress.pedal | 236011 | The same song once round, with a MORPH pedal sweeping 32 engine knobs on six lanes and no governor: what the block costs when nothing is given up. With the governor on, the worst block of the scene with chords is 109% of a block, estimated at 1.95 cycles an instruction (songs take 1.6 to 2.1) |
| hold.longest | 14094 | The longest the panel holds the audio interrupt off, while a song plays and stopped, in the biggest song there is (16 Grounds, 512 locks each): a kit that changes every engine lands, its old locks are cleared, UNDO takes it back |
| hold.pedal | 22240 | The same for MORPH's pedal: it has all 32 values TEMP can hold and moves them on every pass of the main loop, while that song plays |
| pass.pedal | 112801 | What the main loop does for the panel in one pass while that pedal moves, the picture apart. A picture takes eight passes or so, so this counts eight times in it (263,905 when every pass read the preset library and the pedal looked twice whether it had changed the song's setup) |
| pass.list | 793162 | Working out one picture of PRISM's filter page in that song, before a pixel is drawn: part of a picture's 29 ms (board/Lcd.h drawing()) |
| pass.home | 504721 | Working out one picture of HOME in that song, every Ground full of locks (720,956 when each locked step was searched seven times over) |
| pass.keep | 336064 | That song kept while it plays: the longest pass of copying and comparing it, then packing it a Ground a pass (3,249,280 when all of it was one pass) |
| stress.retune | 191075 | The stress scene with its six synth lanes on MODAL and every knob of all six moved at random in one block, 37 blocks apart, the governor reading the scene's own load; the interrupt's part alone. Harsher than a kit or a card |
| screen.page | 8520661 | Not a block: one page opening, its 27 strips drawn once (gfx::Canvas::raster, the main loop): a noisy backdrop, eight knob caps, forty labels, a filled curve, a comb of columns, a figure. Every key press that opens a page waits for it |
| engine.compile | 1866 | The dearest `compile()` over 200 random sounds of any engine without `kDearCompile`: it runs in the audio interrupt for every lane that changes in a block |
| engine.compile.dear | 12820 | The same for engines marked `kDearCompile` (MODAL), which take turns, a lane a block |
| sampler.voice | 4436 | Sampler (audio/Sampler.h), one hit of the stress scene's KICK_808 two semitones up (gated), the low pass sweeping 9000 -> 1200 Hz at Q 2, high-pass 60 Hz, drive 0.3; re-struck every 128 blocks on one voice so the sweep never settles |
| sampler.grit | 6859 | The same with GRIT: 8 bits, 11,025 Hz, compand 0.5, clip 0.4, drift and wow 0.3 (the moving path) |
| sampler.fine | 5962 | sampler.voice a fifth up: over a step of 1.2 frames a hit is read twice a sample and low-passed, so nothing folds back as a false tone |
| sampler.bend | 4527 | sampler.voice bent a semitone: its pitch worked out again every block, as with the wheel or a mover on it |
| sampler.noteon | 6611 | The four sampled lanes' note-ons in one block: makeHit (pages and a locked DECAY into a SampleHit) and start, as a step striking them all does in the interrupt |
| engine.string | 4231 | String engine, PIPE (the tube tap, Hermite reads, the 40 ms burst run twice by the pick comb), one lane re-struck every 8 blocks, so the burst never ends |
| engine.prism.va | 5170 | PRISM engine, VA: SAW BASS (two polyBLEP oscillators, sub, drive, the ladder), one lane re-struck every 8 blocks |
| engine.prism.va.hicut | 6224 | PRISM, VA: SAW BASS with HI CUT 9500 Hz (three Butterworth SVF stages over the oscillators, 0.25 u), as above |
| engine.prism.va.grit | 10113 | PRISM, VA: SAW BASS through GRIT (engines/PrismGrit.h): BITS 8, RATE 220, COMPAND 1000, DRIFT, LOOP ERR and WOW 500 (CATHODE's character; the converter 0.15 u, mu-law 0.13 u at this rate), the stage out of line in ITCM, its captures in flash |
| engine.prism.pwm | 5779 | PRISM, PWM: PWM PAD (three-pulse ensemble, the SVF low-pass), as above |
| engine.prism.supersaw | 3038 | PRISM, SUPERSAW: HYPER (seven saws), as above |
| engine.prism.supersaw.stack | 3359 | PRISM, SUPERSAW with STACK 4 on the square (CATHODE's unison, VA's mixed-wave loop, 0.31 u a member), as above |
| engine.prism.wavetable | 4324 | PRISM, WAVETABLE: GLASS (integrated table, two frames read and differenced), as above |
| engine.prism.wavetable.card | 4989 | PRISM, WAVETABLE on a card bank: GLASS with BANK 0, its 64 frames of 256 in the SDRAM store (audio/WaveBanks.h; an integrated saw), as above |
| engine.prism.wavetable.card2 | 6837 | PRISM, WAVETABLE with O2 BANK: the card row plus OSC 2 on the same bank (O2 LEVEL 790, frame 0.8, a fifth up): CATHODE's bank + bank |
| engine.prism.fold | 3792 | PRISM, FOLD: FOLD PLUCK (sine-to-triangle source through a sine folder, gain capped by pitch), as above |
| engine.prism.chip | 3379 | PRISM, CHIP: CHIP ARP (25% pulse, a four-step arpeggio at about 24 steps a second), as above |
| engine.prism.additive | 3614 | PRISM, ADDITIVE: DRAWBAR (eight sine partials by the Chebyshev recurrence, 0.06 u a partial), as above |
| engine.prism.formant | 3624 | PRISM, FORMANT: CHOIR (three windowed formant sines restarted each pitch period, breath), as above |
| engine.prism.pd | 5065 | PRISM, PD: PD KEYS (CATHODE's phase distortion, lean pdTick: two steps and a 19-tap half-band a sample), as above |

## Kernel ceilings

Absolute limits on peak rows, because a peak can creep inside the 3% a change may take. `tools/qemu_kernels.py --check` fails a kernel over its
ceiling, whatever its row says. Raising a ceiling is a loosening: a note to the integrator first (who owns this table) and
a reason in the pull request.

| Kernel | Ceiling | Why |
|---|---|---|
| seq.step | 17032 | The sequencer's worst block: count plus 3% |
| seq.step.fill | 28381 | The FILL peak: count plus 3% |
| seq.step.fill.chord | 30949 | The FILL peak with every lane following a chord that is not the one its notes were written over: count plus 3% |
| seq.step.thin | 21455 | Ten lanes' cuts are worked out a lane a block, at PLAY and on a new Ground too (all in one block: 84,798): count plus 3% |
| seq.step.fill.thin | 30899 | THIN's cuts at the FILL peak: count plus 3% |
| stress.step | 170049 | The whole instrument at the step where ten notes start, prebuild on time: count plus 3% |
| stress.movers | 177781 | Forty movers at work must fit in a block of their own (180,000): count plus 3% |
| stress.step.late | 177664 | The bound the governor must assume (no prebuild): count plus 3% |
| stress.voices | 168350 | The most a full voice pool may cost once the governor has taken every rung: count plus 3% |
| stress.kit | 157638 | A kit change on the busiest step, so a landing stays near the step it lands on: count plus 3% |
| stress.songkit | 177912 | A kit change written into a song lands on downbeats, so it stays near the downbeat it lands on: count plus 3% |
| stress.song | 170014 | A song that comes in on a downbeat stays near the scene's own worst step: count plus 3% |
| stress.card | 173919 | A card on every lane (a dealt song lands them on downbeats), so a landing stays near the downbeat it lands on: count plus 3% |
| stress.knobs | 205130 | As many knobs as a song can hold, all moving, on the busiest step: count plus 3% |
| stress.pedal | 266036 | A pedal's move is followed one lane a block and never on a step line: count plus 3% |
| hold.longest | 15422 | What the longest hold adds to a block has to fit beside the block's own work (shipped songs peak at 72%): count plus 3% |
| hold.pedal | 22900 | It comes at every pass, so it must fit beside any block but the very dearest: count plus 1% (twelve more values in a lane's colour and the mix's settings) |
| stress.retune | 205891 | Every lane's sound changing at once on the dearest engine: count plus 3% |
| engine.compile | 1933 | One per cent of a block: ten lanes can change in one. An engine that needs more takes `kDearCompile` |
| engine.compile.dear | 13531 | Seven per cent of a block, one lane a block |
| fx.chorus | 3944 | LFO and glides stay at control rate: count plus 3% |
| fx.duck | 826 | The envelope stays in straight pieces of 16: count plus 3% |

## Not gated

What an engine's voice or a lane's effect costs is its `cost()`, held to the emulator by `tests/qemu/costs.cpp` and `lane_costs.cpp`; what CI costs is `tools/ci_minutes.py`; the effects section
alone, by part and model, is `tests/fx/fx_cost_arm.sh`. What a card measured is in the log in `docs/BOARD_TESTING.md`.
