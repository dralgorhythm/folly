---
name: embedded-perf
description: Audio-path rules, memory map and cost model for the STM32H723. Use when writing code the audio interrupt runs, or for speed, dropouts, flash, RAM and fast memory.
---

# embedded-perf

How to measure, and how far to trust a number: `docs/PERFORMANCE.md`. The chip, its rules and what was tried and refused: `docs/HARDWARE_AUDIT.md`. The limits CI holds: `docs/LEDGER.md`.

**A change with no number does not merge.** Give the kernel's QEMU row before and after, and the board's load when the claim is about the board.

## Where things go

| Region | Size | Use it for |
|---|---|---|
| ITCM | 64 KB | *Code* that misses the 32 KB I-cache in a full mix (note starts, mode changes), picked by `tools/board_cost.py --itcm`. A hot loop gains nothing here. Pick again after an engine lands or leaves |
| DTCM | 128 KB, no wait, no cache | Hot small *data*: the voices, the lanes' patches (`EngineLanes`), their effects' state (`LaneRack`), **the 16 KB stack**, the LCD strip. A class puts its first object here with `memory/FirstFast.h`. **DMA1/2 and SDMMC2 can't reach it** |
| AXI SRAM (RAM_D1) | 320 KB, cached | `.data`, `.bss`, the I2S block (not cached), the note queue, PLATE's short lines; the sound's tables and part of its code (`d1_code.ld`) |
| SRAM1/2 (D2), SRAM4 (D3) | 32 KB, 16 KB | The sound's code (`d2_code.ld`, `d3_code.ld`). D3's first 2 KB are not cached, for I2C transfers. With `DBOY_DEBUG_HOOK` the mailbox has D2 and that code runs from flash |
| SDRAM | 16 MB, cached | What the pages remember (`.sdram_bss`, the main loop's alone), the heap (the picture's list first), the effects' lines, the samples; at its end the texts, tables and code only the main loop uses (`memory/Packed.h`) |
| Flash | 896 KB, cached, 3 wait states | Everything else an interrupt runs or reads, and the packed form of what start-up unpacks |

- **What an interrupt runs or reads never lies in SDRAM's packed part**, but for what one key, press, landing or start asks for (`firmware/platform/rare_code.ld`, by function): nothing a block, step or note of any song a player can make runs. Nothing uses unpacked code or tables before `memory::unpack()`: `tools/pack_image.py` checks.
- **A line of SDRAM costs about 130 cycles** and is gone by the next block. Bandwidth is plentiful; waiting inside the render is the cost.
- **One stack** serves the main loop and the interrupts, and nothing stops it at its end. `tools/stack_check.py` adds up the deepest chains and fails
  under 3 KB to spare. A picture's column array is `gfx/WaveScratch.h`'s, a copy of a `Sound` or `FxSettings` lives in a short scope, and a new table of function pointers goes in the tool's `CALLS`.
- **After start-up nothing allocates:** the heap is sealed (`memory/SdramHeap.h`). Take what you need before `sdramHeapSeal()` in `main()`. The test `first_time` fails on a `new` during a press.

## Rules for code the audio interrupt runs

Engines, worlds, COLOUR, effects, the sequencer's step, the sampler:

1. **`-Os`, with exceptions.** Most audio code is built for size (`firmware/CMakeLists.txt`). A loop of small functions called for every sample gets dearer there (ICE by 60%), so count a new
   engine or effect both ways (`tools/qemu_kernels.py`) and keep it at `-O2`, or on the inlining list, when it does. An `app/` file the interrupt runs is listed in `DBOY_ISR_APP`; its edit-time functions take `DBOY_COLD` (`core/Cold.h`). Worlds stay at `-Os`.
2. **Nothing on first use.** Tables and caches are built in `init` or `warm()`. A note-on or step makes no library call (transcendental maths, 64-bit divide or modulo, 64-bit
   integer to double): work it out a step ahead in the main loop. Plain `double` arithmetic is hardware and fine at control rate; the tick clock and `Wide` phase use it on purpose.
3. **Smoothing and LFOs at control rate** (`lean::kCtl`) with a block-linear ramp, as COLOUR does (the shared ramp: `fx/FxUtil.h`), not a `.next()` per sample.
4. **Per-block control work runs only when something moved** (`laneGen_`), never polled. The main loop names what it turned (`Instrument::watch()`); code inside a block that writes into sounds or
   effects calls `Sequencer::moved()`. A change nobody names is heard late, and `long_play` catches it.
5. **Every kernel has a row in LEDGER, "Kernels"**, and a peak has a ceiling.
6. **No random or cold SDRAM read per sample.** Warm a cold record the block before. Sequential ring and waveguide reads are fine: count the lines a block touches, not the bytes. Rings of one power-of-two size, back to back under one index, push each other out of the cache on
   every sample (four places for addresses 8 KB apart): leave an odd few hundred samples between them. A feedback ring re-quantises on every pass, so choose its precision by a measured noise floor.
7. **One `.cpp` per kernel.** Code added to a shared one changed GCC's inlining and slowed the old path by 2 to 14%, on the M7 only.

## What a number means

- **1 u is one plain voice,** but a card's log and `cost()` count it differently (`docs/PERFORMANCE.md`). The board has about 32 u of `cost()` (`cost::kVoiceBudget`): voices, COLOUR on each busy lane (about 0.36 u, 0 when neutral) and effects.
  So an average voice must cost about 1.4 u or less.
- **CI counts instructions per block** in the emulator, exactly. The host's times and counts do not track the M7: one change was 25 to 37% faster on the host and 5 to 10% in M7 code.
- **Instructions miss the waiting.** `tools/board_cost.py BUILD` plays every shipped song through a model of the caches and SDRAM; `--why ROW BLOCK` names the code and data that waited. Use it for anything in SDRAM or RAM_D1.
  It is an estimate: a card decides.

## Making something cheaper

1. Read the "Audit backlog" in `docs/HARDWARE_AUDIT.md` first: what was tried and refused.
2. Pick the hot spot from the Kernels rows, `board_cost.py --why` or `tools/board_profile.py` (probe). Don't guess. A kernel row is one number: compare it with its neighbour rows, or run
   `tools/arm_check.py` again after each change.
3. Record the baseline (`tools/arm_check.py`), then make one change:
   - **Placement:** state and tables to DTCM; code that misses the I-cache to ITCM.
   - **Keep SDRAM out of the per-sample loop.**
   - **Don't compute what isn't routed.**
   - **Precision:** single precision or fast maths where goldens allow it, measured. Optimisation level is per function or file, never global.
4. Measure again and run the goldens. Cheaper, and the bits unchanged or changed on purpose? Keep it and put the number in the pull request. If not, revert.
