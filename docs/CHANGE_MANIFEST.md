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
