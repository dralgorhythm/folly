---
name: embedded-perf
description: Nemesis's performance budgets, memory topology, and cost model for the STM32H723. Use when optimizing DSP or rendering, placing code/data in fast memory, reasoning about audio dropouts or flash/RAM headroom, or justifying a perf change with numbers.
---

# embedded-perf

## Overview

The budgets and invariants that keep audio glitch-free on real silicon, and the rule
that every perf change carries a measured number. Canonical docs:
`docs/OPTIMIZATION_PLAN.md` (the plan + ground rules), `docs/CATHODE_COST.md` (where a
voice spends its time), `docs/DSP_REVIEW.md` (ITCM/DTCM placement), `docs/FX_ANALYSIS.md`
(FX memory/flash). This skill is the decision frame; those docs hold the measured truth.

## The hardware you're budgeting for

STM32H723ZGT6 — Cortex-M7 @ 550 MHz, FPv5 **double-precision** FPU, and a memory
hierarchy you must place code/data into deliberately:

| Region | Size | Use it for |
|---|---|---|
| ITCM | 64 KB | the hottest *code* (zero-wait fetch): e.g. `modulateSample`, `chainPre`, `processCore`, `midPass` |
| DTCM | 128 KB | hot small *data*: FIR coefficient tables, the 8 KB PD sine table, decimator histories |
| AXI SRAM | 320 KB | general working buffers; render scratch |
| SDRAM (FMC) | 16 MB | sample streaming. **Contended** — the display does *not* share this bus |
| Flash | — | code/const; **free headroom is small (~13 KB on the release image)** |

Key topology fact for rendering: the **NT35510 display is on a 16-bit parallel GPIO
bus, not FMC**. So drawing and sample streaming don't fight for the same bus — but
CPU-driven pixel pushing costs CPU. Don't put the framebuffer in SDRAM where it would
contend with samples.

## Invariants (break these and audio glitches)

1. **Render budget ≤ 70% of the sample period.** 14.5 µs/sample @ 48 kHz (21.9 µs @
   32 kHz). Worst case, with voices + lanes + FX.
2. **No heap allocation** in the audio or render hot path. Pre-allocate; use fixed pools
   and TCM-resident state.
3. **Don't starve audio for pixels.** Rendering is CPU — budget it against the audio
   deadline; see `viewport-redesign` for the dirty-rect approach that keeps it cheap.
4. **Bit-exact unless deliberate.** Anything that changes DSP bits (single precision,
   fast-math, reordered sums) is an explicit step with regenerated/toleranced goldens —
   never a silent side effect. Bit-identical steps are marked in the plan.

## The cost model — measure, don't guess

- **A change with no number does not merge.** Record cycles/sample (DWT counter) for
  the benchmark patches, before and after.
- Host benches (`bench/cost_bench.cpp`, `tests/cost/`) give **relative** costs on Apple
  Silicon / double / `-O2`. The M7 has no NEON, a smaller cache, different float — so
  **absolute numbers differ and the ranking can shift**. Re-run on the board with the
  DWT counter before committing to a cut.
- Know the hot spots before optimizing: per `docs/CATHODE_COST.md`, the PD oscillator's
  **decimating FIR** is the single most expensive function (~15% of a plain voice), then
  the generator; with a heavy filter the **non-linear filter cores** dominate. Modulation
  costs ~8–11% *even when nothing is routed* — a prime target.

## Levers (roughly in order)

1. **Placement** — move the hottest functions to ITCM, their tables to DTCM
   (`tools/gen_itcm.py`, linker sections; P4 in `docs/DSP_REVIEW.md`).
2. **Don't compute what isn't routed** — gate the modulation path.
3. **Build-time subset** — compile only needed filter cores (`DBOY_FILTER_MODELS=…`),
   saving flash and code size.
4. **Precision / math** — single precision or fast-math where goldens allow (deliberate,
   measured, toleranced).
5. **Caches** — D-cache changes (`DBOY_DCACHE`) matter most where state is touched per
   sample (e.g. the FDN reverb).

## Feedback loop

1. Pick the hot spot from `docs/CATHODE_COST.md` (don't guess).
2. Record the baseline (host cycles/sample; board DWT if it's a real cut).
3. Make one lever change.
4. Re-measure + run goldens. Faster *and* bits unchanged (or deliberately regenerated)?
   Keep it, note the number in the PR. Else revert and pick another lever.
