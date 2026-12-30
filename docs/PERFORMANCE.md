# Performance: what limits the board, and how to measure it

Today's numbers aren't on this page, because they change with every merge: "How to measure" says what prints them. The limits a pull request must keep are in
`docs/LEDGER.md`, the chip's facts and rules in `docs/HARDWARE_AUDIT.md`, and how to write fast code in the `embedded-perf` skill.

**What is scarce.** Nearly all the flash over its floor is given out, so whatever adds code brings its own room; what is free, and for whom, is in the issue labelled `queue`. A full card leaves
the samples a few dozen KB over their floor. DTCM, ITCM and RAM_D1 have a few KB each. The dearest songs take about half the processor on average, and near all of it in their worst block.

## How sure a number is

| Word | Means | Trust it |
|---|---|---|
| **measured** | a card or the probe read it on the board; the card's name says which build | for that build. Older cards describe older code |
| **counted** | from the linked image, or instructions in the emulator | to the byte or the instruction, for the commit named. Instructions are not time |
| **modelled** | `tools/board_cost.py`: instructions plus the waits for memory | the mean of a song within about 10%, its dearest block within 5 points, if the song is played as the card plays it; a small part, much less (below) |
| **estimated** | worked out by hand from the others | as a direction |

Write the word, the commit or card, and the command beside any number you add. A limit goes in LEDGER, a card's reading in the log of BOARD_TESTING.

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

Sound is made one block ahead (`DBOY_AUDIO_AHEAD`):

- **`late_blocks` is what a player hears.** It must be 0. `overruns` alone means a block took longer than its own time and borrowed from the next.
- `behind_us_max` is how far it borrowed; under 1,451 us it was paid back.
- A block over 100% does no harm by itself. Several in a row do, and so does a high mean: the screen lives on what the sound leaves.
- The load control (`audio/AheadLoad.h`) takes something away when blocks run near to being late, or when the sound takes 75% of the processor over a fifth of a second, and gives it
  back at 65%. So the average limits what fits.

What a card must show is in the limits of `docs/BOARD_TESTING.md`.

## How far to trust the model

`tools/board_cost.py` was fitted to cards K7 and K10. Here it is beside K20 (0a06548f1): 30 s a song, every lane on, FILL held from the middle on. Shares of a block:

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

- **The mean is 2 points low** on average, LEMON SODA's 6: the main loop throws some of the sound's code out of the cache. The board lies about a fifth of the way from the plain
  table to `--cold`.
- **The dearest block is right on average,** and up to 5 points off for one song. With twelve effects on, one song was 6 over and one 14.
- **Only `--as-card` may be set beside a card.** The plain table plays a few seconds without FILL, and a song's dearest block comes later: 8 points more on average, 17 in RUSH HOUR.
  `load_max_at` in a card's line is the block to look for (`at` in the table). The model leaves out the block in which a song comes in over another.
- **A part is not exact:** half a point off for the sampler and the effects, up to 3 for the lanes' voices.

**Instructions are not cycles.** Whole songs take 1.6 to 2.1 cycles an instruction (modelled), a loop that stays in fast memory about 1.4 (fitted). A saving counted in the emulator shrinks on
the board: 12% was 5% once.

## Two units are both called u

| Where | 1 u is | Share of a block |
|---|---|---|
| A card's log (`units_x100`, `slots_units_x100`) | 7,968 cycles a block: 249 a sample, the plain voice alone | 2.1% |
| `cost()`, `cost/CostTable.h`, the 32 u budget | 5,300 instructions a block, which the load control takes as 9,562 cycles | 2.5% |

So 1 u of `cost()` reads as about 1.2 u in a log. Say which you mean, or use a share of a block.

## The screen

A pixel costs about 65 ns on the bus, so the whole screen takes 34 ms and a page redraws only what changed. Each page's budget is in LEDGER, "Screens". Under a dense song a picture took up to 1.54
times its estimate, so estimates are multiplied by 1.54.

## How to measure

| To know | Run | Takes |
|---|---|---|
| What a change costs: flash, memory, stack, instructions | `tools/arm_check.py` (`--seed` writes the ledger's rows) | 2 to 7 min |
| What is free in each memory, and what every song costs | `tools/resources.py`, after `arm_check.py` | 3 min more |
| What a song costs, with the waits | `tools/board_cost.py BUILD --rows N` | a minute; every song, two |
| Every new knob and mover at once | `tools/board_cost.py BUILD --slots 4 --control --ahead --knobs --blocks 12000` | two minutes |
| Which code and data cost it | `tools/board_cost.py BUILD --why N mean` | under a minute |
| Who took the SDRAM | `tools/sample_room.py ELF --spends` | seconds |
| The deepest path of the stack | `tools/stack_check.py ELF` | seconds |
| What a page redraws | `python3 tools/run_tests.py tests/build -R screen_budget` | a minute |
| Real time | a card, `docs/BOARD_TESTING.md` | an evening |

`BUILD` is `firmware/build-ci/head` after `arm_check.py`, and `ELF` is `dboy_cathode.elf` in it.

## Where flash can still come from

The floor is no store for features: it keeps a card build linking (LEDGER, "Regions"). There is one copy of nearly everything, and the built-in songs, kits and texts are only 28 KB packed,
so neither is a way out. What is left costs load:

- **Compiling the sound's code for size** is on for most of it (47 KB back). The sampler, GRAIN's voice, TAPE, PUNCH's recorder and PRISM's two loops stay at speed: cards K14 and K15 timed them
  up to 19% dearer.
- **Running a third of it packed, from SDRAM,** gives as much back and failed on card K13: 9 to 18 points more at a song's peak. What the sound runs only now and then
  (a MIDI key, a sound being tried) does lie there, by function: `firmware/platform/rare_code.ld`. A KB there gives a third of one back.
- **All of it at a plain `-Os`** gives 66 KB, and the mean rises by 13 points with effects on four lanes.
- **An order for the code left in flash** (`firmware/platform/code_order.ld`, `tools/board_cost.py --order`) is worth 0.2 points now, and it ages in a few merges, so the list is empty.
  Count it again if much of the sound's code goes back to flash.
- **The ITCM list ages** as the sound's code moves: a day-old one cost 1.1 points. CI's ARM job fails when a voice's code has left it.
- **The packer** (`tools/squeeze.cpp`) follows eight ways at once and packs in about 10 seconds. Sixteen give 0.7 KB more and take half as long again; the board notices neither.
- **What is unpacked into SDRAM** grows by 16 KB at a time out of the samples' room (`PACKED_BYTES`, `firmware/CMakeLists.txt`). `tools/pack_image.py --check` says how much is used.
- **DTCM under the stack** is free, and is what a stack that runs over would hit.
