---
name: embedded-perf
description: Nemesis's performance budgets, memory topology, and cost model for the STM32H723. Use when optimizing DSP or rendering, placing code/data in fast memory, reasoning about audio dropouts or flash/RAM headroom, or justifying a perf change with numbers.
---

# embedded-perf

## Overview

The budgets and invariants that keep audio glitch-free on real silicon, and the rule
that every perf change carries a measured number. Canonical docs:
`docs/HARDWARE_AUDIT.md` (silicon ground truth, contract, profiling playbook, backlog),
`docs/OPTIMIZATION_PLAN.md` (the plan + ground rules), `docs/CATHODE_COST.md` (where a
voice spends its time), `docs/DSP_REVIEW.md` (ITCM/DTCM placement), `docs/FX_ANALYSIS.md`
(FX memory/flash). This skill is the decision frame; those docs hold the measured truth.

## The hardware you're budgeting for

Ground truth (with sources, gaps and the full contract): **`docs/HARDWARE_AUDIT.md`**. The
decision-relevant subset:

| Region | Size | Reach / cost | Use it for |
|---|---|---|---|
| ITCM | 64 KB (default TCM_AXI_SHARED split) | CPU + MDMA only; 0 WS | *code* that misses the 32 KB I-cache in a full mix (note starts, mode changes), picked by `tools/gen_itcm.py` within its budget. A hot loop gains nothing here (K0, K3B, K6C). Pick again after an engine lands or leaves |
| DTCM | 128 KB | CPU + MDMA only; 0 WS; no D-cache | hot small *data*: FIR pools, PD sine table, voice state, the LCD strip (960×20 = 38.4 KB). **Never a DMA1/2/SDMMC2 target** |
| AXI SRAM | 320 KB | cached; DMA1/2 + SDMMC2 IDMA reach it | `.data/.bss`, **the stack** (DTCM move staged as `DBOY_STACK_DTCM`, #68), I2S DMA block (MPU non-cacheable), FxSection (~65 KB), `frameArena` (`gfx::kFrameArenaBytes` 48 KB; busiest frame 33.5 KB, held by the screen tests). ~69% used (2026-12-21) |
| SRAM1/2 (D2), SRAM4 (D3) | 16+16 KB, 16 KB | SRAM4 is the only RAM BDMA reaches; both MPU non-cacheable | the debug mailbox (19.8 KB, `.RAM_D2`, clocked and cleared by `debugHookEarly`); I2C scratch in `.RAM_D3` |
| SDRAM (FMC, 120 MHz SDCLK) | 16 MB | MPU Normal, non-shareable, **WBWA**; ~110-120 CPU cycles per 32 B line fill (UNVERIFIED) | engine heap + sample pool. Bandwidth is plentiful; **line-fill stalls inside the render ISR** are the cost |
| Flash | 896 KB app | 3 WS @ 275 MHz, I-cached | cold code (usage: CI's ARM job; floor 64 KB in LEDGER). Global -O3 overflows the ITCM list |

- **Clock:** 550 MHz needs VOS0 + the CPUFREQ_BOOST option bit (which disables TCM ECC);
  Boot reports the option bits in the mailbox (#78) but nothing falls back if boost is clear. Without boost the spec ceiling is 520 MHz (−5.5% budget).
- **Display:** 540×960 Novatek-class panel (likely *not* a true NT35510, whose GRAM caps at
  480×864) bit-banged on GPIOB/GPIOD, **no TE line**. ~65 ns ≈ 36 cycles per pixel best case;
  DMA/timer offload buys CPU, not speed (PD4/WR has no timer AF). Details in `viewport-redesign`.
- **Audio:** 44.1 kHz, 32-frame blocks (0.73 ms), render runs in the DMA1_Stream2 HT/TC ISR.
  It shares NVIC preempt level 0 with SDMMC2, I2C4, BDMA, FMC and TIM14 (inherited from stock); audio alone there
  measured no difference on the board (K0, #69).

## Cost units, the ledger and what CI measures (the redesign)

- **Cost unit (u)** = one plain lean voice = 249 cycles/sample at 550 MHz (`cost/LeanCostTable.h`).
  The governor's 85% line is ~31 u at 520 MHz, in **three lines**: voices × `EngineDesc::cost()`
  + busy lanes × `colour::cost()` (~0.36 u, 0 when neutral) + awake effects (5 u target), so an
  average voice must cost about 1.4 u or less. Measured lines: `board/board-budgets.md` (project
  files) and `docs/LEDGER.md`; per-engine cost is checked on the board per checkpoint, never as a merge gate.
- **CI's cost metric is instructions per audio block**, per kernel, from the ARM build under
  `qemu-system-arm -M mps2-an500 -icount` (deterministic, firmware flags), ratcheted. Host x86
  counts and host ns do **not** track the M7 (the same change measured 25-37% faster on the
  host, 5-10% on M7 code), so they are recorded, never gated. Units come from a **per-kernel**
  host-to-board ratio from DWT runs; a kernel without one is reported as "no board ratio yet".
- **One translation unit per kernel.** Adding code to a shared `.cpp` changed GCC's inlining
  and slowed the old path 2-14% on M7 code only.
- **Memory ledger** (`docs/LEDGER.md`): budget per owner per region from the ARM `.map`.
  Floors (RAM_D1 24 KB, DTCM 8 KB, flash 64 KB, SDRAM heap 256 KB) are ratchets until met.
  ITCM has no free-bytes floor: what `gen_itcm.py`'s budget leaves free is to be spent on purpose; its gate is
  that the list fits and that the hot code stays in it (`tools/itcm_cover.py`: HOT_FIRST bytes placed,
  a LEDGER line, 512 B under fails: a renamed function leaves the voice in flash with every count
  unchanged), plus the
  share of profile samples running from flash on the board.
- **One 16 KB stack for the main loop and the audio interrupt, and nothing stops it at its end** (below it is unused DTCM, today)**.** `tools/stack_check.py` adds up the deepest chains and fails
  under 2 KB to spare. A column array for a picture is `gfx/WaveScratch.h`'s, not a local; a new table of function pointers goes in the tool's `CALLS`.
- **After start-up nothing allocates; the heap is sealed** (`memory/SdramHeap.h`). Take what is needed once, before `sdramHeapSeal()` in `main()`;
  ctest `first_time` fails on a `new` during a press, and NEMDIAG counts them (`late_allocs`).
- Board truth (measured vs estimated numbers): `board/board-budgets.md` in the project files;
  quote E numbers as estimates.

## Audio-path rules (each one checkable in review)

Code the audio ISR runs (engines, worlds, COLOUR, effects, the sequencer's step, the sampler):
1. **`-O2`.** `DBOY_COLD_OS` puts `-Os` on whole folders. An `app/` file the ISR runs is listed in
   `DBOY_ISR_APP` (`firmware/CMakeLists.txt`, -O2) and its edit-time functions take `DBOY_COLD`
   (`core/Cold.h`). Moving the sequencer files there cut seq.step 14% (W1, PR 557); marking hot
   functions alone gave 3.7%, because inline helpers keep the file's level.
2. **Nothing on first use.** Tables and caches are built in `init`/`warm()` (row `stress.first`); a
   note-on or step makes no library call (libm transcendental, 64-bit divide or modulo, 64-bit
   integer to double): build it a step ahead in the main loop (P11 spare). Plain `double`
   arithmetic is hardware on FPv5-D16 and fine (the tick clock and Wide phase use it on purpose).
3. **Smoothing and LFOs at control rate** (`lean::kCtl` with a block-linear ramp, the way COLOUR does), not a
   per-sample `.next()`; one shared ramp type.
4. **Per-block control work runs only when a generation moved** (`laneGen_`-style), never polled.
5. **Every kernel has a QEMU row**: the sampler, sequencer and mixer included (the sampler had none),
   and peak rows have a ceiling.
6. **No random or cold SDRAM read per sample** (sequential ring and waveguide reads are fine); cold
   records are warmed the block before (W5). A ring's precision is chosen per ring with a measured
   noise floor (a feedback ring re-quantises every pass).

## The cost model — measure, don't guess

- **A change with no number does not merge.** Record cycles/sample (DWT counter) for
  the benchmark patches, before and after.
- Host benches (`bench/engine_cost.cpp`, `tests/cost/`) give **relative** costs on Apple
  Silicon / double / `-O2`. The M7 has no NEON, a smaller cache, different float — so
  **absolute numbers differ and the ranking can shift**. Re-run on the board with the
  DWT counter before committing to a cut.
- Know the hot spots before optimizing: per `docs/CATHODE_COST.md`, the PD oscillator's
  **decimating FIR** is the single most expensive function (~15% of a plain voice), then
  the generator; with a heavy filter the **non-linear filter cores** dominate. Modulation
  costs ~8–11% *even when nothing is routed* — a prime target.

## Levers (roughly in order)

0. **Configuration before algorithms** — the audit backlog (`docs/HARDWARE_AUDIT.md` § Audit
   backlog, with status). Landed: FPDSCR FZ|DN (#79), boost/TCM option bytes reported (#78), MPU
   region-0 (#80). Staged, awaiting a board A/B (`docs/BOARD_TESTING.md`): stack → DTCM, NVIC
   audio alone, SD 24 MHz, codec MCLK-first. Unmeasured on the board: CPU headroom with the lean
   voice, so take a DWT baseline before any cut.
1. **Placement** — tables and state to DTCM; code that misses the I-cache to ITCM (`tools/gen_itcm.py`).
2. **Keep SDRAM out of the per-sample loop** — stage each sampler voice's next-block span into
   DTCM at block start (MDMA only if the copy profiles hot); split engine heap and sample pool
   across SDRAM bank quadrants.
3. **Don't compute what isn't routed** — gate the modulation path.
4. **Build-time subset** — compile only needed filter cores (`DBOY_FILTER_MODELS=…`).
5. **Precision / math** — single precision or fast-math where goldens allow (deliberate,
   measured, toleranced). `Wide` stays `double` on purpose (phase/pitch); audit *per-sample*
   F64 with objdump, never `-Werror=double-promotion`. Optimisation level is per function/file
   (flash ceiling), never global.

What does **not** pay on this board: bigger audio blocks (ISR overhead ≈0.1%), global `-O3`,
LCD DMA, faster I2C (codec caps I2C3 at 400 kHz), a framebuffer, SDRAM write-through.

## Feedback loop

1. Pick the hot spot from `docs/CATHODE_COST.md` or a board profile (don't guess); the
   measurement recipes are the playbook in `docs/HARDWARE_AUDIT.md`.
2. Record the baseline (host cycles/sample; board DWT if it's a real cut).
3. Make one lever change.
4. Re-measure + run goldens. Faster *and* bits unchanged (or deliberately regenerated)?
   Keep it, note the number in the PR. Else revert and pick another lever.
