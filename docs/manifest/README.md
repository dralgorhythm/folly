# Change manifest entries (one file per PR)

From 2026-12-21, a PR that changes a golden or loosens `docs/LEDGER.md` adds **one new file here**, named
`<date>-<topic>.md` (for example `2026-12-21-folly-splash.md`), holding its row of the manifest table:

```
| 2026-12-21 | R03 | What changed, by how much | Why | Who asked |
```

The second cell names the work (an issue or a topic). Not the PR's number: nobody knows it before the push.

The rules are those of [../CHANGE_MANIFEST.md](../CHANGE_MANIFEST.md): every cell filled, append-only (a file is never
edited or removed once merged), and the audit deputy reads every entry at wave close. `tools/check_manifest.py` reads
the frozen table there and every file here as one list. A new file per PR means two PRs' lines never conflict, so a
manifest line no longer holds a PR behind the head of a hot-file queue.
