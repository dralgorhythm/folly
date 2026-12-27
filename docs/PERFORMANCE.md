# Performance and resources: what the board has, what Folly uses, what limits it

Start here before an audit or a feature that costs something. This page holds today's totals, how far to trust them and how to get them again. The limits a pull request
must keep are in `docs/LEDGER.md`, the chip's facts and rules in `docs/HARDWARE_AUDIT.md`, what each card measured in the log of `docs/BOARD_TESTING.md`, and how to write
fast code in the `embedded-perf` skill.

## In short

- **Processor:** the dearest songs take about half of it on average, and on card K12 their worst block took 75 to 97%. A block may
  now borrow from the next, so the average limits what fits, and the load control thins the sound by the average too.
- **Samples' memory:** the tightest of all. With a full card it is a few dozen KB over its floor.
- **Flash:** nearly all of what lies over its floor is given out, so whatever adds code brings its own room. What is free today, and for whom: the issue labelled `queue`.
- **Fast memory:** little in DTCM and ITCM, and about 4 KB over its floor in RAM_D1: the pages' notes left it for SDRAM, and 23 KB more of the sound's code came (#1176). The stack has about 1 KB more than the margin it must keep.
- **Screen:** on card K12 none of 74 pages took more than 33 ms for a picture. One picture did while presets were scrolled (106 ms).

## How sure a number is

| Word | Means | Trust it |
|---|---|---|
| **measured** | a card or the probe read it on the board; the card's name says which build | for that build. Older cards describe older code |
| **counted** | from the linked image, or instructions in the emulator | to the byte or the instruction, for the commit named. Instructions are not time |
| **modelled** | `tools/board_cost.py`: instructions plus the waits for memory | the mean of a song within about 10%, its dearest block within 5 points, if the song is played as the card plays it; a small part, much less (below) |
| **estimated** | worked out by hand from the others | as a direction |

Write the word, the commit or card, and the command beside any number you add. A total goes in the table below, a limit in LEDGER, a card's reading in the log.
Elsewhere, point to them: a copied number is wrong within a day.

## Today

`tools/arm_check.py`, then `python3 tools/resources.py`, rewrite this table: for an audit, a card or a release.
A feature's pull request leaves it alone, or two of them collide on it. Nothing checks that it is fresh, so read its commit first.

<!-- tools/resources.py writes from here -->
Of `81abbeda2`, 2026-12-25. Memory: counted. Songs: modelled on a full card, load control off, every lane sounding.

| Where | Used | Free | Floor | Over the floor |
|---|---:|---:|---:|---:|
| FLASH | 866.1 KB of 896.0 KB | 29.9 KB | 18.0 KB | 11.9 KB |
| ITCMRAM (its limit is `gen_itcm.py --budget`) | 60.2 KB of 63.8 KB | 3.6 KB |  |  |
| DTCMRAM | 114.3 KB of 128.0 KB | 13.7 KB | 8.0 KB | 5.7 KB |
| RAM_D1 | 287.9 KB of 320.0 KB | 32.1 KB | 24.0 KB | 8.1 KB |
| RAM_D2 (the debug mailbox) | 19.3 KB of 32.0 KB | 12.7 KB |  |  |
| RAM_D3 | 0.0 KB of 16.0 KB | 16.0 KB |  |  |
| PACKED: the end of the SDRAM, what flash holds packed | 812.8 KB of 896.0 KB | 83.2 KB |  |  |
| FLASH, the same with a board session (`DBOY_BOARD_SESSION`) | 882.7 KB | 13.3 KB | | |
| Stack, the deepest path the code has | 12.0 KB of 16.0 KB | 4.0 KB | 3.0 KB | 1.0 KB |
| SDRAM: what a full card leaves the samples | 10,803.0 KB of 15,488.0 KB | 4,685.0 KB | 4,650.0 KB | 35.0 KB |

| Song | Mean of a block | Dearest block | Could be added to every block | Lanes | Sampler | Effects | Sequencer | The rest |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| KITE SEASON | 48% | 70% | 22% | 20.8 | 8.2 | 10.7 | 6.2 | 2.4 |
| VENDING MACHINE | 44% | 63% | 29% | 18.8 | 7.1 | 14.7 | 0.5 | 2.5 |
| LAST CAROUSEL | 41% | 56% | 30% | 10.7 | 9.2 | 18.4 | 0.4 | 2.2 |
| MIRROR BALL | 40% | 63% | 29% | 14.1 | 9.0 | 13.2 | 0.9 | 2.5 |
| LOW TIDE | 39% | 52% | 32% | 9.8 | 8.7 | 18.3 | 0.5 | 2.1 |
| STRESS | 28% | 62% | 46% | 8.5 | 6.0 | 10.8 | 0.4 | 2.4 |
| FULL MIX | 31% | 66% | 42% | 8.5 | 6.0 | 14.3 | 0.4 | 2.2 |
| DEMO SONG | 14% | 34% | 56% | 1.1 | 3.3 | 4.8 | 2.7 | 2.0 |
| The middle of the 34 Starters, column by column | 30% | 49% | 40% |  |  |  |  |  |
<!-- to here -->

A floor is free room that no pull request may use (LEDGER). DTCMRAM's free part lies under the stack. PACKED is reserved whether or not it is used, and is not in the
samples' 15,360 KB.

The songs are their first 4.4 seconds, on the kits and samples of a full card. Played for 20 seconds, the seven of K12's comparison below moved by at most half a point on the mean and
eight on the dearest block, but the demo, which starts nearly empty, goes from 16 to 20% and from 36 to 46 in half a minute.

*Could be added* is what would fit in every block before one is late or the sound takes 75% of the processor. The load control judges by the
same two (`audio/AheadLoad.h`). The last columns are the shares of the mean.

## Where the processor's time goes

A block is 32 samples: 0.73 ms, or 377,324 cycles at 520 MHz.

1. **The sampler and GRAIN.** Every Starter but NIGHT OWLS plays sampled drums from the card. In the five dearest the sampler takes 10 to 20 points of a block, and in three of them GRAIN is
   the dearest engine or close to it. They compute; they hardly wait.
2. **The shared effects**, 11 to 25 points. PLATE and HALL spend much of theirs waiting for their lines in SDRAM. DELAY mostly computes.
3. **The other voices**, PRISM first where a song leans on it.
4. **COLOUR and the mix**, spread thin over every busy lane.
5. **The sequencer.** Small on average. Where ten lanes start a note at once it takes 14,000 instructions, about a tenth of the full mix's worst block (counted).
6. **The rest**: what the instrument looks up in every block whether or not anything changed.

About a fifth of an average block is waiting for memory. A line of 32 bytes from SDRAM costs 92 cycles, or 130 when it lies in another row (measured, K9); from AXI memory about 15 and from
flash about 60 (both fitted). So one voice that touches ten new SDRAM lines a block pays about 0.3% of the processor for that alone.

`tools/board_cost.py BUILD --why ROW mean` names the functions and the data behind this for any song.

## When a block is late

Sound is made one block ahead (`DBOY_AUDIO_AHEAD`, on in every build since #1491; card K11's third build tried it), and that changed what counts:

- **`late_blocks` is what a player hears.** It must be 0. `overruns` alone means a block took longer than its own time and borrowed from the next.
- `behind_us_max` is how far it borrowed; under 1,451 us it was paid back.
- A block over 100% does no harm by itself. Several in a row do, and so does a high mean: the screen lives on what the sound leaves.
- The load control uses the spare block (with `DBOY_AUDIO_AHEAD`, since #1680; `audio/AheadLoad.h`): one dear block costs no effect. It takes something away when blocks run near to being late,
  or when the sound takes 75% of the processor over a fifth of a second, and gives it back at 65%. No late block on K12. What a hand feels of it is still to be tried (#1206).
- **Older notes say a block is late from 93%, or from 180,000 instructions.** That was right up to card K10, and still is for a build with `DBOY_AUDIO_AHEAD=OFF`.

What a card must show is in the limits table of `docs/BOARD_TESTING.md`.

## What the wave of 26 December costs together

Main at `681adb1d` against `0a06548f`, the build on card K20: every song for 9 seconds with the kits of a full card, modelled, sound made a block ahead. Shares of a block, the average of 37 songs:

| Played | Mean, K20 | Mean, main | Dearest block, K20 | Dearest block, main | KITE SEASON's dearest, main |
|---|---:|---:|---:|---:|---:|
| As they ship | 31.1 | 31.9 | 53.7 | 54.9 | 78.4 |
| Twelve effects on four lanes (`--slots 4`) | 45.7 | 46.7 | 69.4 | 70.8 | 96.2 |
| ... and the mix's four gold Movers | | 49.7 | | 73.3 | 98.8 |
| ... and LOW CUT, TILT and WIDTH up on ten lanes, DIFFUSION and LOOP IN (`--knobs`) | | 58.2 | | 85.2 | 104.4 |
| ... and forty Movers on those knobs | | 66.0 | | 95.7 | 111.1 |

- **No block is late in any of them.** Up to the gold Movers the load control takes nothing away. With every new knob up it does in four songs: KITE SEASON, VENDING MACHINE and LAST CAROUSEL, in that order, then hardly TWO WEATHERS.
  It goes by the average there, and rests the lanes' own effects long before a block could come late. With the forty Movers it does in 15.
- The fourth row has LOW CUT as one loop for both sides (1,220 instructions a block for a lane, 1,736 before); the fifth hasn't.
- The longest time the panel holds the sound off is 14,731 instructions against 14,543, and under the pedal 22,641 against 22,371 (counted).
- **Pictures** (instructions and pixels of the page while a knob turns, estimated): EQ, FILTER, COMP and PUMP take 5 to 15 ms on average, up to 0.8 more than on K20, and 22 at most. KNOBS held on HOME is no dearer than
  HOME. CABLES with clocks and pulses on all four wires takes 6.6 ms, 8.2 at most. Working a picture out, about 2 ms, comes on top. The mix's MODEL swaps the scene, one picture of about 42 ms, which goes out in pieces.

`tools/board_cost.py BUILD --slots 4 --control --ahead --knobs --blocks 12000` plays the fourth row, in two minutes.

## How far to trust the model

It was fitted to cards K7 and K10. Here it is beside K20 (0a06548f1, the card's own build on both sides): 30 s a song, every lane on, FILL held from the middle on. Shares of a block:

| Song | Mean, model | Mean, board | Dearest, model | Dearest, board |
|---|---:|---:|---:|---:|
| Demo set | 22.7 | 23.8 | 45.2 | 41.6 |
| NIGHT MAP | 33.0 | 31.5 | 58.1 | 53.7 |
| TWO WEATHERS | 32.1 | 33.4 | 64.2 | 67.5 |
| RUSH HOUR | 34.0 | 34.7 | 90.5 | 89.5 |
| FAULT LINE | 30.8 | 33.9 | 54.2 | 55.0 |
| SUNDAY RADIO | 36.7 | 39.9 | 69.6 | 66.1 |
| KITE SEASON | 47.1 | 48.9 | 84.8 | 90.1 |
| LEMON SODA | 40.2 | 46.4 | 84.4 | 85.7 |

- **The mean is 2 points low** on average, LEMON SODA's 6. The main loop throws some of the sound's code out of the cache: the board lies about a fifth of the way from this table to `--cold`.
- **The dearest block is right on average,** and up to 5 points off for one song. With twelve effects and the load control on, MIRROR BALL was 1.5 under and KITE SEASON 6 over. VENDING MACHINE was 14 over, not yet explained.
- **Only `--as-card` may be set beside a card.** The plain table plays a few seconds without FILL, and a song's dearest block comes later: beside 9 s of it, FILL and the second time through a tune add 8 points on average, 17 in RUSH HOUR.
  Until 27 December the two were compared as they were, and this page said that the board's dearest blocks were 9 to 36 points higher than the model's. `load_max_at` in a part's line is the block to look for (`at` in the table).
  The model leaves out the block in which a song comes in over another.
- **A part is nearer than it was, not exact.** In VENDING MACHINE the sampler is right to a tenth of a point (10.3), the effects half a point high, the lanes' voices 3 high; in MIRROR BALL the voices are 1.5 low.
- **Play a song as the card does.** Starters got card kits after K11, and until 24 December the tool went on playing them on the factory kits: 3 to 30 points too low
  (`--bare` still does it). **A song's figure from before that day, here, in an issue or in a pull request, is too low**, and so is a sum over songs. A saving measured there still
  holds for the code it touched, but its share of a real song is smaller.

**Instructions are not cycles.** Whole songs take 1.6 to 2.1 cycles an instruction (modelled), a loop that stays in fast memory about 1.4 (fitted). A saving counted in the emulator shrinks on the board: 12% was 5% once.

## Two units are both called u

| Where | 1 u is | Share of a block |
|---|---|---|
| A card's log (`units_x100`, `slots_units_x100`) | 7,968 cycles a block: 249 a sample, the plain voice alone | 2.1% |
| `cost()`, `cost/CostTable.h`, the 32 u budget | 5,300 instructions a block, which the load control takes as 9,562 cycles | 2.5% |

So 1 u of `cost()` reads as about 1.2 u in a log. Say which you mean, or use a share of a block.

## Start-up, on card K12 (measured)

The first picture came 1.0 s after power-on and the sound after 4.5 s (K11: 1.3 and 7.3). That was a board session, whose log checks the whole card before the sound: 2.2 s of it. A player's
own start has not been timed: the aim is sound in under 2 s. `boot_at` in NEMDIAG.TXT times each step, and [start-up.md](board_checks/start-up.md) says what the next card must show.

## The screen

A pixel costs three stores to the bus, about 65 ns, so the whole screen takes 34 ms and a page redraws only what changed. K12 drew each of 74 pages in under 33 ms. Each page's budget is in LEDGER, "Screens". On K11 the longest
picture of a page took what was estimated (0.99 of it at the middle), and up to 1.54 times that under a dense song (#1568), so estimates are multiplied by 1.54.

## How to measure

| To know | Run | Takes |
|---|---|---|
| What a change costs: flash, memory, stack, instructions | `tools/arm_check.py` (`--seed` writes the ledger's rows) | 2 to 7 min |
| The table above | `python3 tools/resources.py` | 3 min more |
| What a song costs, with the waits | `tools/board_cost.py BUILD --rows N` | a minute; every song, two |
| Which code and data cost it | `tools/board_cost.py BUILD --why N mean` | under a minute |
| Who took the SDRAM | `tools/sample_room.py ELF --spends` | seconds |
| The deepest path of the stack | `tools/stack_check.py ELF` | seconds |
| What a page redraws | `python3 tools/run_tests.py tests/build -R screen_budget` | a minute |
| Real time | a card, `docs/BOARD_TESTING.md` | an evening |

`BUILD` is `firmware/build-ci/head` after `arm_check.py`, and `ELF` is `dboy_cathode.elf` in it.

## Flash: what the free part is for

What lies above the floor is all there is to spend, and the floor is not a store for features: it keeps a card build linking, and that build is the real limit (the table).
A session's code and tables take 14.6 KB, also with every place and sound of card K14 in (counted), so 16 KB is the lowest floor that keeps its promise; the 4 KB above that are for
more runs. There is
one copy of nearly everything (256 B of identical functions, counted), and the built-in songs, kits and texts are only 28 KB packed, so neither is a way out. The packed form knows
what an instruction looks like and foretells each byte by two things before it (`memory/PackedForm.h`: 26 KB less than plain LZMA, counted 2026-12-26). What is left
costs load. Bytes are counted, load is modelled over the 33 songs of `tools/board_cost.py`, in points of a block; *cold* is the same with an empty instruction cache at every
block (`--cold`), and the board lies between the two (1be0264c; the last row fa6d2847; the first counts the constants behind the code as read from SDRAM too, the second does not yet, so it is a little low):

| Way | Back | Mean | Mean, cold | Dearest block, average | State |
|---|---:|---:|---:|---:|---|
| Most of the sound's code compiled for size, with an ITCM list of its own | 46.9 KB | +1.0 | +0.4 | -0.5, cold -0.5 | on, but for the sampler, GRAIN's voice, TAPE and PUNCH's recorder: card K14 timed the first two 19% and 13% dearer, a song's mean up to 4.5 points (limit 2.5). At speed again they take 3.7 KB back, and card K15 still timed a mean up to 3.1 points more, PRISM's lanes and AMP first: PRISM's two loops are at speed again and its voice and AMP's model run from ITCM (#1176; a later card times it). Takes no SDRAM |
| A third of the sound's code packed and run from SDRAM (#1608) | 46.7 KB | +1.2 | +3.8 | +4.6, cold +7.2 | no. Card K13: +2.2 to +3.6 mean, +9 to +18 at a song's peak: failed (`BOARD_TESTING.md`, the log). Takes 112 KB of SDRAM |
| Both of them | 89.0 KB | +2.0 | +4.0 | +4.6, cold +7.1 | no, as the second |
| The rest of the sound's code packed too | about 63 KB | +0.6 | +6.3 | +5.6, cold +13.4 | not built. Static constructors and the scale tables stand in the way, and its 158 KB of SDRAM do not fit beside this one in the 896 KB kept (#1597) |
| All of the sound's code at a plain `-Os` | 65.6 KB | +3.8 | +3.5 | +6.1, cold +6.4 | no: with effects on four lanes the mean rises by 13 points |

The first row is of 49440d91, after the sampler and GRAIN got cheaper (#1670, #1671), the next two are of 23b30bd2, all with the card's kits in the songs (#1664), which play far more of the code that is packed: before, that way seemed to cost +0.5, cold +1.1. The last
two are older and leave the kits out, so they are too low. With AMP, ROOM and DELAY on four lanes of nine dense songs the mean rises by 1.0 for the first way, cold 0.7, and by 0.5 and
4.8 for the second. The first way's worst cases, every knob and a pedal at once, count 2.3 to 9.6 points more instructions (`tools/qemu_kernels.py`, `stress.*`).
The ITCM list ages as the sound's code moves: a day-old one cost another 1.1 points with effects, and CI's ARM job now fails when a voice's code has left it. Copying COLOUR, the lanes' code and their faders to RAM_D1 instead
of running them from SDRAM saves at most half a point for 20 KB of it (modelled), so it is not done. How much a pull request may add
now is in the issue labelled `queue`.

The busy code that stays in flash can lie there in an order of its own (`firmware/platform/code_order.ld`, `tools/board_cost.py --order`), so that its lines don't throw each other out of
the cache. It was worth 0.6 to 1.9 points of the mean until ROOM, a lane's DELAY and the Movers ran from RAM_D1 (PR 2187). Now it is worth 0.2, the dearest blocks don't move (modelled), and it
ages in a few merges. So the list is empty, for a release too. If `DBOY_MORE_SOUND_IN_D1` is ever turned off, count it again.

## Room that nobody uses yet

- **Little SDRAM behind the packed code.** It has 1 MB and `tools/pack_image.py --check` says how much is used and warns at the last 8 KB. It grows by 16 KB at a time out of the samples' room (`PACKED_BYTES`, `firmware/CMakeLists.txt`), as long as what stays there (all but what is only copied on) is at most 1 MB: 176 KB more for a player's build (counted), 144 for a card's, which has 32 KB more already. The samples pay nothing for a step when 16 KB more of what is only copied on (the code for ITCM and RAM_D1) stand before it: the heap has that part back. The other way is a table back in plain flash: fonts, the splash and the kits' tables went for 0.47 B of flash each byte (#1176), since they pack badly.
- **DTCM under the stack.** Free, but it is what a stack that runs over would hit.

## What nobody has measured

- A loaded song's first block: its real cost, against a model that leaves it out.
- What AXI memory and flash cost a line. Both are fitted.
- A player's own start, without a board session.
- The SDRAM from cold and at 60 °C (#71). Current draw and heat.
- Anything merged after the build of the last card in the log.
