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
| 2026-12-19 | S05 (#129) | Audio goldens `factory-demo`, `fx-{delay,reverb,chorus,comp,amp}` (exact and `fw`) and `factory-techno` re-rendered; hit-list goldens now carry the sequencer's own ticks (`tests/play/golden`: header text in all 5, and `demo-v0-standin`'s 828 hits after its bar-9 tempo twist move to their true ticks; same 1,565 hits). Before the change the six scenes on the default project (swing 12) were exact against a build with the stretch map turned off, so their move is the stretch map alone; techno (no swing, 132 BPM) moves at 75 dB from 1-sample rounding of step starts (anchor x n instead of a running sum). No golden depends on PROB, so the new dice move none | C1 (contract §1, signed off): ticks become samples only through one swing stretch map, so arpeggios and gates inside a swung step stretch or squeeze with it instead of running at the unswung length; the old hit recorder inferred ticks from samples at the boot tempo, wrong after a tempo change; PROB, arp RANDOM and slice dice are counted (`rnd(seed, lane, tick, purpose)`) instead of one stream | Issue #129 (S05 brief), architecture deputy |
