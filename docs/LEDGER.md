# Memory ledger

What each memory region of the board firmware may spend, checked on every pull request by `tools/mem_ratchet.py`
in CI's ARM job (the PR's link against its base's, same runner, same toolchain).

Who owns what: the board deputy owns the measured numbers, the build-order deputy owns the budgets, the audit
deputy owns the floors and the ratchet rules. **Loosening a number here (a larger growth, a smaller floor, a row
removed) needs a line in [CHANGE_MANIFEST.md](CHANGE_MANIFEST.md)**; CI checks that (`tools/check_manifest.py`).

## Rules

For each region, `delta` is the PR's used bytes minus its base's, and `free` is region size minus used.

1. **Growth.** `delta` may not exceed the region's growth per PR.
2. **Floor, once met, holds.** If the base has at least `floor` bytes free, the PR must too.
3. **Floor not yet met is a ratchet.** If the base has less than `floor` free, the PR may not use more than
   the base (`delta <= 0`), so the region only gets better until a merge lifts it over the floor.
4. **ITCM has no free-bytes floor.** `tools/gen_itcm.py` fills ITCM up to its `--budget` by design, so free
   ITCM says nothing. Its gate is that the ITCM region's used bytes fit that budget (the default in
   `gen_itcm.py`, read from there). Whether hot code actually runs from ITCM is a board-profile question.

The numbers are bytes. Today's free space and the design's spending plan: `research/sequencing-plan.md` §7 in the
project files. SDRAM is not a link-time region; its 256 KB floor is checked on the host later (S01c and on).

## Regions

<!-- tools/mem_ratchet.py reads this table: region, floor (free bytes, or -), growth per PR (bytes). -->
| Region | Floor (free bytes) | Growth per PR (bytes) | Why |
|---|---:|---:|---|
| FLASH | 102400 | 8192 | 100 KB is never spent (plan §7); a kernel is about 3 KB |
| RAM_D1 | 24576 | 1024 | 24 KB floor; 13.7 KB free today, so a ratchet until S03's pools free it |
| DTCMRAM | 8192 | 1024 | 8 KB floor; the stack may move here (DBOY_STACK_DTCM) |
| ITCMRAM | - | - | gate: used bytes fit `gen_itcm.py --budget` (rule 4) |

## CPU estimates per unit (not gated)

Voice units (1 u = one plain lean voice, 249 cycles/sample at 550 MHz on the board; the governor's line is 33 u at 550,
~31 u at 520: `board/board-budgets.md` in the project files). Host estimates until K3 gives each kernel its board ratio.

| Unit | Cost | Kind | Source |
|---|---|---|---|
| Drum engine (S10, #196) | 0.62 to 0.91 u per voice (kick 0.62, tom 0.69, clap 0.79, snare 0.91); `cost()` 0.78 to 1.06 as an upper bound | host estimate, no board ratio yet | callgrind Ir per voice-sample against `lean_bench -1`, `bench/engine_cost.cpp` |
| COLOUR stage (S10, #196) | 0 neutral; filter 0.44, drive 0.15, bits 0.11, rate 0.13; filter + env + drive about 0.5 u per busy lane (ten busy lanes is up to about 5 to 6 u) | host estimate, no board ratio yet | host ns against the lean voice, `bench/engine_cost.cpp` |
