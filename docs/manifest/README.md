# Change manifest (one file per pull request)

A pull request that changes a golden (any file under a `golden/` folder) or loosens `docs/LEDGER.md` (a larger growth, a smaller floor, a row removed)
adds **one new file here**, `<date>-<topic>.md`, holding one table row with every cell filled:

```
| 2026-12-21 | #196 | What changed, by how much | Why | Who asked |
```

The second cell names the work (an issue or a topic), not the pull request's number: nobody knows it before the push. For audio, give the SNRs the gate printed.
A file is never edited or removed once merged. CI checks that the row exists (`tools/check_manifest.py`), not that it is right: the audit deputy reads
every one, and a reason that does not hold up is a finding.
