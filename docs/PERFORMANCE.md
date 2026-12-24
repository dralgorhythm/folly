# Performance and resources: what the board has, what Folly uses, what limits it

Start here before an audit or a feature that costs something. This page holds today's totals, how far to trust them and how to get them again. The limits a pull request
must keep are in `docs/LEDGER.md`, the chip's facts and rules in `docs/HARDWARE_AUDIT.md`, what each card measured in the log of `docs/BOARD_TESTING.md`, and how to write
fast code in the `embedded-perf` skill.

## In short

- **Processor:** the dearest songs take just under a third of it on average, their worst block about half. A block may
  now borrow from the next, so the average limits what fits, except that the load control still thins the sound when one block reaches 90%.
- **Samples' memory:** the tightest of all. With a full card it is a few dozen KB over its floor.
- **Flash:** under 3 KB over its floor, so whatever adds code must bring its own room. A build for a card has a quarter as much free.
- **Fast memory:** little in DTCM and ITCM, more in RAM_D1. The stack has about 1 KB more than the margin it must keep.
- **Screen:** no page takes more than 33 ms for a picture, by estimate (30.9 the longest, #1568). On card K11, before that change, seven of 90 did, up to 53.

## How sure a number is

| Word | Means | Trust it |
|---|---|---|
| **measured** | a card or the probe read it on the board; the card's name says which build | for that build. Older cards describe older code |
| **counted** | from the linked image, or instructions in the emulator | to the byte or the instruction, for the commit named. Instructions are not time |
| **modelled** | `tools/board_cost.py`: instructions plus the waits for memory | the mean of a song within about 10%; a single block or a small part, much less (below) |
| **estimated** | worked out by hand from the others | as a direction |

Write the word, the commit or card, and the command beside any number you add. A total goes in the table below, a limit in LEDGER, a card's reading in the log.
Elsewhere, point to them: a copied number is wrong within a day.

## Today

`tools/arm_check.py`, then `python3 tools/resources.py`, rewrite this table: for an audit, a card or a release.
A feature's pull request leaves it alone, or two of them collide on it. Nothing checks that it is fresh, so read its commit first.

<!-- tools/resources.py writes from here -->
Of `1a189b20`, 2026-12-24. Memory: counted. Songs: modelled, load control off, every lane sounding.

| Where | Used | Free | Floor | Over the floor |
|---|---:|---:|---:|---:|
| FLASH | 869.2 KB of 896.0 KB | 26.8 KB | 24.0 KB | 2.8 KB |
| ITCMRAM (its limit is `gen_itcm.py --budget`) | 57.9 KB of 63.8 KB | 5.8 KB |  |  |
| DTCMRAM | 114.2 KB of 128.0 KB | 13.8 KB | 8.0 KB | 5.8 KB |
| RAM_D1 | 275.0 KB of 320.0 KB | 45.0 KB | 24.0 KB | 21.0 KB |
| RAM_D2 (the debug mailbox) | 19.3 KB of 32.0 KB | 12.7 KB |  |  |
| RAM_D3 | 0.0 KB of 16.0 KB | 16.0 KB |  |  |
| PACKED: the end of the SDRAM, what flash holds packed | 685.7 KB of 1,024.0 KB | 338.3 KB |  |  |
| FLASH, the same with a board session (`DBOY_BOARD_SESSION`) | 888.8 KB | 7.2 KB | | |
| FLASH, ... and the panel not packed (`DBOY_PACKED_MORE=OFF`) | 915.7 KB | **19.7 KB too big** | | |
| Stack, the deepest path the code has | 11.9 KB of 16.0 KB | 4.1 KB | 3.0 KB | 1.1 KB |
| SDRAM: what a full card leaves the samples | 10,172.0 KB of 15,360.0 KB | 5,188.0 KB | 5,120.0 KB | 68.0 KB |

| Song | Mean of a block | Dearest block | Could be added to every block | Lanes | Sampler | Effects | Sequencer | The rest |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| SUNDAY RADIO | 30% | 49% | 40% | 16.6 | 0.2 | 8.6 | 2.8 | 2.3 |
| TWO WEATHERS | 30% | 48% | 43% | 16.7 | 0.2 | 9.7 | 0.9 | 2.5 |
| MIRROR BALL | 28% | 50% | 44% | 15.4 | 0.2 | 9.4 | 0.8 | 2.4 |
| VENDING MACHINE | 27% | 52% | 43% | 14.6 | 0.2 | 9.6 | 0.4 | 2.4 |
| NIGHT OWLS | 26% | 45% | 46% | 7.0 | 0.2 | 15.0 | 2.1 | 2.2 |
| STRESS | 32% | 68% | 42% | 9.3 | 8.2 | 11.3 | 0.5 | 2.8 |
| FULL MIX | 36% | 73% | 38% | 9.6 | 8.3 | 15.3 | 0.6 | 2.5 |
| DEMO SONG | 12% | 31% | 57% | 2.5 | 0.3 | 4.9 | 2.2 | 2.2 |
| The middle of the 30 Starters, column by column | 19% | 41% | 53% |  |  |  |  |  |
<!-- to here -->

A floor is free room that no pull request may use (LEDGER). DTCMRAM's free part lies under the stack. PACKED is reserved whether or not it is used, and is not in the
samples' 15,360 KB.

The songs are their first 4.4 seconds. Played for half a minute, the dearest came within two points on the mean and six on the dearest block, but the demo, which starts
nearly empty, goes from 12 and 32% to 17 and 40 (at 8c94b6b6).

*Could be added* is what would fit in every block before one is late or the sound takes 75% of the processor. Today less fits unnoticed: until `DBOY_AHEAD_LOAD` is on, the
load control acts when one block reaches 90%, so take the dearest block from 90 as well, and the smaller of the two is the room. The last columns are the shares of the mean.

## Where the processor's time goes

A block is 32 samples: 0.73 ms, or 377,324 cycles at 520 MHz.

1. **The lanes' voices, PRISM first.** In four of the five dearest songs they are more than half of the mean. They compute; they hardly wait.
2. **The shared effects**, a quarter to more than half. PLATE spends more time waiting for its lines in SDRAM than computing. DELAY mostly computes.
3. **COLOUR and the mix**, spread thin over every busy lane.
4. **The sequencer.** Small on average. Where ten lanes start a note at once it takes 14,000 instructions, about a tenth of the full mix's worst block (counted).
5. **The rest**: what the instrument looks up in every block whether or not anything changed.

About a fifth of an average block is waiting for memory. A line of 32 bytes from SDRAM costs 92 cycles, or 130 when it lies in another row (measured, K9); from AXI memory about 15 and from
flash about 60 (both fitted). So one voice that touches ten new SDRAM lines a block pays about 0.3% of the processor for that alone.

`tools/board_cost.py BUILD --why ROW mean` names the functions and the data behind this for any song.

## When a block is late

Sound is made one block ahead (`DBOY_AUDIO_AHEAD`, on in every build since #1491; card K11's third build tried it), and that changed what counts:

- **`late_blocks` is what a player hears.** It must be 0. `overruns` alone means a block took longer than its own time and borrowed from the next.
- `behind_us_max` is how far it borrowed; under 1,451 us it was paid back.
- A block over 100% does no harm by itself. Several in a row do, and so does a high mean: the screen lives on what the sound leaves.
- The load control still acts on the old lines, in time or not: at 85% on average it takes something away, at 90% in one block it acts at once
  (`cost/Governor.h`). `DBOY_AHEAD_LOAD` lets it use the spare block, and waits for a card.
- **Older notes say a block is late from 93%, or from 180,000 instructions.** That was right up to card K10, and still is for a build with `DBOY_AUDIO_AHEAD=OFF`.

What a card must show is in the limits table of `docs/BOARD_TESTING.md`.

## How far to trust the model

It was fitted to cards K7 and K10, then compared with K11's first build (65e70928, which did not yet make a block ahead). The songs were new to it; the demo with every lane on
is a scene K10 played too. *Thinned*: the board's load control was taking things away and the model's was not. Shares of a block:

| Scene | Mean, model | Mean, board | Dearest, model | Dearest, board |
|---|---:|---:|---:|---:|
| Demo, every lane on | 32.0 | 31.9 | 58.0 | 55.9 |
| NIGHT MAP | 39.4 | 39.9 | 91.9 | 82.5 |
| FAULT LINE | 41.8 | 44.2 | 76.4 | 85.2 |
| RUSH HOUR, thinned | 40.1 | 40.4 | 78.0 | 110.6 |
| TWO WEATHERS, thinned | 50.4 | 45.7 | 87.3 | 105.7 |

- **The mean holds:** within 6% in the three where both played the same thing. The thinned two say little, and the full mix is left out: the board had PLATE off
  (47.9 and 84.4%), the model on (62.6 and 107.7%).
- **The dearest block does not.** The model misses the block in which a song comes in, the two readings over 100%. Take a peak from a card.
- **PRISM was 5 to 22% dearer on the board** than the model says. It has been rewritten since (#1592, a third cheaper by the model), so read it again on the next card. PLATE, CHORUS and the demo's sequencer are within 4%, COMP, METAL and the mix within 7 to 15%, DELAY and
  the sampler within 18%: a part's figure is a direction, not a price.
- One part does not fit: K11's part DEMO read 25.6% against 32.1 modelled. K9 read 32.2 for that part, and K11 had fewer voices sounding (5, not 7). Not explained.

Cards older than K7 say that PLATE computes more than it waits. The model says the opposite, and the lines it counts, at the price K9 measured, bear it out.

**Instructions are not cycles.** Whole songs take 1.6 to 2.1 cycles an instruction (modelled), a loop that stays in fast memory about 1.4 (fitted). A saving counted in the emulator shrinks on the board: 12% was 5% once.

## Two units are both called u

| Where | 1 u is | Share of a block |
|---|---|---|
| A card's log (`units_x100`, `slots_units_x100`) | 7,968 cycles a block: 249 a sample, the plain voice alone | 2.1% |
| `cost()`, `cost/CostTable.h`, the 32 u budget | 5,300 instructions a block, which the load control takes as 9,562 cycles | 2.5% |

So 1 u of `cost()` reads as about 1.2 u in a log. Say which you mean, or use a share of a block.

## Start-up, on card K11 (measured)

The first picture came 1.3 s after power-on and the sound after 7.3 s, 3.2 of them spent reading every preset file, which later builds do only once (#1512). K10's sound took 3.7 s. Both
were board sessions, which also check the whole card first. A player's own start has not been timed: the aim is sound in under 2 s, and an estimate from K10's steps says about that. `boot_at` in NEMDIAG.TXT times each step, and [start-up.md](board_checks/start-up.md) says what the next card must show.

## The screen

A pixel costs three stores to the bus, about 65 ns, so the whole screen takes 34 ms and a page redraws only what changed. Each page's budget is in LEDGER, "Screens". On K11 the longest
picture of a page took what was estimated (0.99 of it at the middle), and up to 1.54 times that under a dense song (#1568), so estimates are multiplied by 1.54.

## How to measure

| To know | Run | Takes |
|---|---|---|
| What a change costs: flash, memory, stack, instructions | `tools/arm_check.py` (`--seed` writes the ledger's rows) | 2 to 7 min |
| The table above | `python3 tools/resources.py` | 2 min more |
| What a song costs, with the waits | `tools/board_cost.py BUILD --rows N` | a minute; every song, two |
| Which code and data cost it | `tools/board_cost.py BUILD --why N mean` | under a minute |
| Who took the SDRAM | `tools/sample_room.py ELF --spends` | seconds |
| The deepest path of the stack | `tools/stack_check.py ELF` | seconds |
| What a page redraws | `python3 tools/run_tests.py tests/build -R screen_budget` | a minute |
| Real time | a card, `docs/BOARD_TESTING.md` | an evening |

`BUILD` is `firmware/build-ci/head` after `arm_check.py`, and `ELF` is `dboy_cathode.elf` in it.

## Flash: what the free part is for

What lies above the floor is all there is to spend, and the floor is not a store for features: it keeps a card build linking, and that build is the real limit (the table).
On 2026-12-23 about 16 KB lay above it, meant for building in the 446 sounds that need no sample (#1550, 16.7 KB packed). That room has been spent since, on songs and
faster code, so those sounds stay on the card until something makes new room. There is
one copy of nearly everything (256 B of identical functions, counted), and the built-in songs, kits and texts are only 28 KB packed, so neither is a way out. What is left
costs load. Bytes are counted, load is modelled over the 33 songs of `tools/board_cost.py`, in points of a block; *cold* is the same with an empty instruction cache at every
block (`--cold`), and the board lies between the two (1be0264c; the last row fa6d2847; the first counts the constants behind the code as read from SDRAM too, the second does not yet, so it is a little low):

| Way | Back | Mean | Mean, cold | Dearest block, average | State |
|---|---:|---:|---:|---:|---|
| A third of the sound's code packed and run from SDRAM (`DBOY_PACKED_SOUND`) | 46.6 KB | +0.5 | +1.1 | +1.3, cold +2.0 | built, off, waits for K13 (`board_checks/packed-sound.md`) |
| The rest of the sound's code the same way | about 63 KB | +0.6 | +6.3 | +5.6, cold +13.4 | not built: K13's price decides. Static constructors, the scale tables and the SDRAM left stand in the way |
| All of the sound's code at `-Os` instead | 65.9 KB | +3.8 | not run | +6.0 | the other way to the rest, if K13 says that code from SDRAM is dear |

With AMP, ROOM and DELAY on four lanes of nine dense songs the first way costs 2.8 points of the mean, cold. Copying COLOUR, the lanes' code and their faders to RAM_D1 instead
of running them from SDRAM saves at most half a point for 20 KB of it (modelled), so it is not done. How much a pull request may add
now is in the issue labelled `queue`.

## Room that nobody uses yet

- **256 KB of SDRAM.** The packed code has 1 MB to itself and fills two thirds. The chip can switch off eighths of that region, so the last two could go to the samples, or the last one with `DBOY_PACKED_SOUND` on (#1597).
- **RAM_D3, 16 KB, and 13 KB of RAM_D2.** Neither is cached, so they suit small buffers and not sound. DMA1 and 2 reach both, the CPU only at the bus clock.
- **DTCM under the stack.** Free, but it is what a stack that runs over would hit.

## What nobody has measured

- A loaded song's first block: its real cost, against a model that leaves it out.
- What AXI memory and flash cost a line. Both are fitted.
- A player's own start, without a board session.
- The SDRAM from cold and at 60 °C (#71). Current draw and heat.
- Anything merged after card K11's build (65e70928), until the next card is in the log.
