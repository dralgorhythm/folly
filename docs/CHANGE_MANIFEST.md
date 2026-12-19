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
| 2026-12-19 | S11 (#132) | Added the Metal render goldens (`tests/engines/golden/metal_{closed_hat,open_hat,cymbal,cowbell,bell}.wav`, 16-bit mono, ≤ 0.5 s, 176 KB, toleranced at 1e-3 max abs). The Drum goldens did not move (moving Drum's noise helpers and its ParamDef rows changed no sample) | New engine, and the C3 freeze: pinned only inside the demo deputy's Metal bounds (research/kernel-bounds.md) | Issue #132 (S11 brief), bounds by the demo deputy |
