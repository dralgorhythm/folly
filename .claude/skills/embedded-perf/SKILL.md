---
name: embedded-perf
description: Audio-path rules, memory map and cost model for the STM32H723. Use when writing code the audio interrupt runs, or for speed, dropouts, flash, RAM and fast memory.
---

# embedded-perf

## Overview

The budgets and invariants that keep audio glitch-free on real silicon, and the rule
that every perf change carries a measured number. Canonical docs:
`docs/PERFORMANCE.md` (today's totals and what limits us), `docs/HARDWARE_AUDIT.md` (silicon ground truth, contract, profiling playbook, what was refused) and
`docs/LEDGER.md` (what each kernel costs and each region holds, checked by CI). This skill is
the decision frame; those hold the measured truth.

## The hardware you're budgeting for

Ground truth (with sources, gaps and the full contract): **`docs/HARDWARE_AUDIT.md`**. The
decision-relevant subset:

| Region | Size | Reach / cost | Use it for |
|---|---|---|---|
| ITCM | 64 KB (default TCM_AXI_SHARED split) | CPU + MDMA only; 0 WS | *code* that misses the 32 KB I-cache in a full mix (note starts, mode changes), picked by `tools/board_cost.py --itcm` from the songs' dearest blocks, within a budget; `tools/gen_itcm.py` checks each part alone. Packed in flash, and there only after `memory::unpack()`. A hot loop gains nothing here (K0, K3B, K6C). Pick again after an engine lands or leaves |
| DTCM | 128 KB | CPU + MDMA only; 0 WS; no D-cache | hot small *data*: the voices, the lanes' compiled patches (`EngineLanes`), their effects' state (`LaneRack`), shared tables, **the stack**, the LCD strip (38.4 KB). A class puts its first object here with `memory/FirstFast.h`. **Never a DMA1/2/SDMMC2 target** |
| AXI SRAM | 320 KB | cached; DMA1/2 + SDMMC2 IDMA reach it | `.data/.bss`, I2S DMA block (MPU non-cacheable), the note queue, PLATE's short lines, `frameArena` (`gfx::kFrameArenaBytes`). At its start the sound's tables and code: MODAL, STRING, METAL, GRAIN, DRUM, six effects, and what the main loop runs with the sound held (`d1_code.ld`, `d1_more.ld`), packed in flash, read-only once unpacked |
| SRAM1/2 (D2), SRAM4 (D3) | 16+16 KB, 16 KB | SRAM4 is the only RAM BDMA reaches; cached but for D3's first 2 KB | code: PRISM, FM (D2), COLOUR (D3), cached and read-only once unpacked, packed in flash (`d2_code.ld`, `d3_code.ld`); I2C scratch in `.RAM_D3`, D3's first 2 KB, not cached. A build with `DBOY_DEBUG_HOOK` has the mailbox in D2 and that code in flash |
| SDRAM (FMC, 120 MHz SDCLK) | 16 MB | MPU Normal, non-shareable, **WBWA**; about 130 CPU cycles per 32 B line fill (measured on K9: 92 for the next line, 130 in another row) | at its start what the pages remember from one picture to the next (`.sdram_bss`: the main loop's alone, cleared by `memory::sdramHeapEnable()` and not to be named before; `tools/pack_image.py` checks); the heap; the effects' lines; the samples get what is left; at its end 960 KB of texts, tables and most of the code only the main loop runs, packed in flash and unpacked at start-up (`memory/Packed.h`). What an interrupt reads or runs stays in flash: `tools/pack_image.py` checks. Bandwidth is plentiful; **line-fill stalls inside the render ISR** are the cost |
| Flash | 896 KB app | 3 WS @ 275 MHz, I-cached | cold code (usage: CI's ARM job; floor in LEDGER). Global -O3 overflows the ITCM list |

- **Clock:** 520 MHz (`DBOY_CPU_520`). 550 needs the CPUFREQ_BOOST option bit, which is clear on the board we have.
- **Display:** 540×960 Novatek-class panel (likely *not* a true NT35510, whose GRAM caps at
  480×864) bit-banged on GPIOB/GPIOD, **no TE line**. ~65 ns ≈ 36 cycles per pixel best case;
  DMA/timer offload buys CPU, not speed (PD4/WR has no timer AF). Details in `viewport-redesign`.
- **Audio:** 44.1 kHz, 32-frame blocks (0.73 ms), render runs in the DMA1_Stream2 HT/TC ISR.
  It shares NVIC preempt level 0 with SDMMC2 (inherited from stock); audio alone there
  measured no difference on the board (K0, #69).

## Cost units, the ledger and what CI measures (the redesign)

- **Cost unit (u)** = one plain voice = 249 cycles/sample at 550 MHz (`cost/CostTable.h`).
  Two units go by that name (`docs/PERFORMANCE.md`): a card's log counts 7,968 cycles a block, `cost()` counts 5,300 instructions, about 1.2 of the log's.
  The governor's 85% line is ~32 u of `cost()` at 520 MHz, in **three lines**: voices × `EngineDesc::cost()`
  + busy lanes × `colour::cost()` (~0.36 u, 0 when neutral) + awake effects (5 u target), so an
  average voice must cost about 1.4 u or less. Measured lines: the board check log in
  `docs/BOARD_TESTING.md` and `docs/LEDGER.md`; per-engine cost is checked on the board per checkpoint, never as a merge gate.
- **CI's cost metric is instructions per audio block**, per kernel, from the ARM build under
  `qemu-system-arm -M mps2-an500 -icount` (deterministic, firmware flags), ratcheted. Host x86
  counts and host ns do **not** track the M7 (the same change measured 25-37% faster on the
  host, 5-10% on M7 code), so they are recorded, never gated. Units come from a **per-kernel**
  host-to-board ratio from DWT runs; a kernel without one is reported as "no board ratio yet".
- **Instructions miss the waiting.** `tools/board_cost.py BUILD` plays every shipped song through a model of the caches and SDRAM and gives its
  mean and dearest block, and the room left; `--why ROW BLOCK` names the code and data that waited. Use it for anything that lives in SDRAM or
  RAM_D1 (an estimate, about 10% off on average; a card decides).
- **One translation unit per kernel.** Adding code to a shared `.cpp` changed GCC's inlining
  and slowed the old path 2-14% on M7 code only.
- **Memory ledger** (`docs/LEDGER.md`): budget per owner per region from the ARM `.map`.
  Its floors are ratchets until met; the samples' room in SDRAM has one too (`tools/sample_room.py`).
  ITCM has no free-bytes floor: what `gen_itcm.py`'s budget leaves free is to be spent on purpose; its gate is
  that the list fits and that the hot code stays in it (`tools/itcm_cover.py`: HOT_FIRST bytes placed,
  a LEDGER line, 512 B under fails: a renamed function leaves the voice in flash with every count
  unchanged), plus the
  share of profile samples running from flash on the board.
- **One 16 KB stack for the main loop and the audio interrupt, and nothing stops it at its end** (below it is unused DTCM, today)**.** `tools/stack_check.py` adds up the deepest chains and fails
  under 3 KB to spare. A column array for a picture is `gfx/WaveScratch.h`'s, a `Sound` or `FxSettings` copy lives in a short scope; a new table of function pointers goes in the tool's `CALLS`.
- **After start-up nothing allocates; the heap is sealed** (`memory/SdramHeap.h`). Take what is needed once, before `sdramHeapSeal()` in `main()`;
  ctest `first_time` fails on a `new` during a press, and NEMDIAG counts them (`late_allocs`).
- Board truth (measured vs estimated numbers): the board check log in `docs/BOARD_TESTING.md`;
  quote E numbers as estimates.

## Audio-path rules (each one checkable in review)

Code the audio ISR runs (engines, worlds, COLOUR, effects, the sequencer's step, the sampler):
1. **For size, with exceptions.** Audio code is built at `-Os` too (`firmware/CMakeLists.txt`, "Most of what the audio
   interrupt runs"). A loop of small functions called for every sample gets dearer there (ICE by 60%), so count a new
   engine or effect both ways (`tools/qemu_kernels.py`) and keep it at `-O2`, or on the inlining list, when it does.
   An `app/` file the ISR runs is listed in `DBOY_ISR_APP`; its edit-time functions take `DBOY_COLD` (`core/Cold.h`).
2. **Nothing on first use.** Tables and caches are built in `init`/`warm()` (row `stress.first`); a
   note-on or step makes no library call (libm transcendental, 64-bit divide or modulo, 64-bit
   integer to double): build it a step ahead in the main loop (P11 spare). Plain `double`
   arithmetic is hardware on FPv5-D16 and fine (the tick clock and Wide phase use it on purpose).
3. **Smoothing and LFOs at control rate** (`lean::kCtl` with a block-linear ramp, the way COLOUR does), not a
   per-sample `.next()`; one shared ramp type.
4. **Per-block control work runs only when something moved** (`laneGen_`-style), never polled. A change nobody names is heard late (`long_play` catches it):
   the main loop names what it turned (`Instrument::watch()`, before its spare work), and code inside a block that writes into sounds or effects calls `Sequencer::moved()`.
5. **Every kernel has a QEMU row**: the sampler, sequencer and mixer included (the sampler had none),
   and peak rows have a ceiling.
6. **No random or cold SDRAM read per sample** (sequential ring and waveguide reads are fine); cold
   records are warmed the block before (W5). A ring's precision is chosen per ring with a measured
   noise floor (a feedback ring re-quantises every pass). A line of SDRAM costs about 130 cycles and is gone by the next block, so count the
   places a block touches, not the bytes. Rings of one power-of-two size, back to back under one index, push each other out of the cache on
   every sample (four places for addresses 8 KB apart): leave an odd few hundred samples between them.

## The cost model — measure, don't guess

- **A change with no number does not merge.** Record the kernel's QEMU row before and
  after, and the board's load (DWT) when the claim is about the board.
- Host timings (`bench/engine_cost.cpp`) are relative at best: the M7 has no NEON and a smaller
  cache, so the ranking can shift. Compare `docs/LEDGER.md` Kernels rows (`tools/arm_check.py`),
  then the board. Emulator gains shrink there: 12% counted was 5% measured (W1), and W5's gave nothing.
- Know the hot spots first: the Kernels rows rank kernels, `tools/board_profile.py` (probe) functions.

## Levers (roughly in order)

0. **Look first at what was tried and refused**: `docs/HARDWARE_AUDIT.md`, "Audit backlog". What waits for a card is staged (`docs/BOARD_TESTING.md`).
1. **Placement** — tables and state to DTCM; code that misses the I-cache to ITCM (`tools/board_cost.py --itcm`). Sound code does not
   run from SDRAM: a third of it there cost 9 to 18 points at a song's peak (card K13).
2. **Keep SDRAM out of the per-sample loop.**
3. **Don't compute what isn't routed** — gate the modulation path.
4. **Precision / math** — single precision or fast-math where goldens allow (deliberate,
   measured, toleranced). `Wide` stays `double` on purpose (phase/pitch); audit *per-sample*
   F64 with objdump, never `-Werror=double-promotion`. Optimisation level is per function/file
   (flash ceiling), never global.

What does **not** pay on this board: bigger audio blocks (ISR overhead ≈0.1%), global `-O3`,
LCD DMA, faster I2C (codec caps I2C3 at 400 kHz), a framebuffer, SDRAM write-through.

## Feedback loop

1. Pick the hot spot from the Kernels rows or a board profile (don't guess); the
   measurement recipes are the playbook in `docs/HARDWARE_AUDIT.md`.
2. Record the baseline (`tools/arm_check.py`; board DWT if it's a real cut).
3. Make one lever change.
4. Re-measure + run goldens. Faster *and* bits unchanged (or deliberately regenerated)?
   Keep it, note the number in the PR. Else revert and pick another lever.
