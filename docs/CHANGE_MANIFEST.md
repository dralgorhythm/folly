# Change manifest

One line per pull request that changes a golden (any file under a `golden/` folder: the screen goldens, the audio
render goldens, and the ones that follow) or loosens [LEDGER.md](LEDGER.md) (a larger growth, a smaller floor, a
row removed). CI fails such a PR without a new line here (`tools/check_manifest.py`), and fails any PR that edits
or removes an existing line: the manifest is append-only.

The line is visible, not enforced: CI checks that it exists, not that it is right. The audit deputy reads every
line at wave close, and a reason that does not hold up becomes a blocking finding. So say what moved and by how
much (for audio, the SNRs the gate printed), why, and who asked for it.

<!-- tools/check_manifest.py: a line is a table row below with every cell filled in. Add rows at the end. -->
| Date | PR | What changed | Why | Who asked |
|---|---|---|---|---|
| 2026-12-19 | S01a (#119) | Added the audio render goldens (`tests/audio/golden`: 39 scenes, exact with contraction off, and `golden/fw` at 60 dB with the production flags) and the ledger (`docs/LEDGER.md`) | The proof gate for behaviour-preserving phase A (audit B1, B3, B4) | Audit deputy, via the build-order deputy |
| 2026-12-19 | S10 (#196) | Added the Drum render goldens (`tests/engines/golden/drum_{kick,snare,clap,tom}.wav`, 16-bit mono, ≤ 0.5 s, 136 KB, toleranced at 1e-3 max abs) | New engine: pinned only inside the demo deputy's kernel bounds (research/kernel-bounds.md); no existing golden moved | Issue #127 (S10 brief), bounds by the demo deputy |
| 2026-12-19 | S01b (#204) | Added the hit-list goldens (`tests/play/golden`: 5 scripts, `(tick lane vel rank)` at step resolution plus screen hashes at named shots; held to them byte for byte by the host and the WASM build of the same runner) | The play-through gate the world and tick streams merge through (S05, S08, S09); no firmware change, so nothing moved | Build-order deputy (issue #120) |
| 2026-12-19 | S08 (#126, PR #194) | Added the Fireflies hit goldens (`tests/worlds/golden/fireflies_hits.golden`: 4 presets × 3 seeds × 16 bars, an FNV-1a hash per run); new file, nothing existing moved | The first world kernel; the goldens pin it only inside the demo deputy's groove bounds, which were committed before the kernel. Two bounds were revised by the demo deputy before any golden existed: Scattered Spread ≥ 90% → ≥ 50% (8 evenly spaced fireflies max out at 87.5%), Locked ≤ 10%; convergence split into a jump that locks within 2 bars and a linear K ramp over 8 bars | Issue S08 (build order); bounds and their revision by the demo deputy |
| 2026-12-19 | D00 (#175) | Replaced `tests/play/golden/demo-v0-standin.hits` with `demo-v0.hits`: DEMO V0's own 32-bar play-through, 786 hits (14 a bar opening, 26 to 29 build, 33 to 36 peak, 9 to 12 break, FILL bar 15 at 36) plus 6 screen shots | The stand-in was a placeholder until DEMO V0 existed (S01b said to swap it); no firmware change | Demo deputy, via S01b (#120) |
| 2026-12-19 | S01c follow-up (#121) | Added the exact engine/COLOUR tier golden (`tests/engines/golden/exact.txt`: an FNV-1a hash per case, contraction off) and re-seeded the Kernels rows that were local counts with CI's, under a Toolchain line; new file, no existing golden moved | Audit wave 1a F2 (#226) and F4: a refactor inside the 1e-3 tolerance was invisible, and the rows must be the pinned compiler's | Audit deputy, via the build-order deputy |
| 2026-12-19 | P09 (#212) | Added the board-config effects render golden (`tests/fx/golden/stress.f32`: the stress scene through `FxSection` with float DSP and half-rate cores, three 4,096-frame windows, gated at 60 dB by ctest `fx_render`) | The "same sound" line of design §12.3 had no golden in the board's effects configuration (the audio goldens run the effects at full rate in double); made from main before the cost work, so nothing moved | Issue #212, integrator |
| 2026-12-19 | S09 (#131) | Added the Aftershock hit goldens (`tests/worlds/golden/aftershock_hits.golden`: 4 presets × Mischief 0 and 48 × 3 seeds × 16 bars, the fixture input, an FNV-1a hash per run); new file, nothing existing moved | The second world kernel, which freezes C2; the goldens pin it only inside its groove bounds (`tests/worlds/AftershockBounds.h`), committed before the kernel | Issue S09 (build order); bounds by S09, sent to the demo deputy |
