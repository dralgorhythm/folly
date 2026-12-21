# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 70 of 297 presets pass (24%)**, card files and built-in presets together. Strict: 68. Wide envelope: 85. Factory lanes: 26 of 42.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 18 | 18 | 19 |
| presets2 | 37 | 6 | 6 | 6 |
| synthwave | 19 | 5 | 5 | 5 |
| techno | 16 | 5 | 5 | 7 |
| synthpop | 12 | 4 | 4 | 6 |
| trance | 11 | 1 | 1 | 2 |
| ebm | 10 | 3 | 3 | 4 |
| royksopp | 19 | 6 | 6 | 7 |
| delerium | 12 | 2 | 2 | 4 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 18 | 16 | 22 |
| builtin | 3 | 2 | 2 | 3 |
| factory | 42 | 26 | 26 | 29 |

## What blocks the 227 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| gap: bank | 92 | 58 |
| envelope (note 40) | 57 | 14 |
| spectrum p95 (note 64) | 39 | 3 |
| gap: osc2-interval | 38 | 8 |
| envelope (note 64) | 37 | 3 |
| spectrum p95 (note 40) | 32 | 2 |
| spectrum mean (note 64) | 29 | 0 |
| gap: grit | 25 | 6 |
| spectrum mean (note 40) | 23 | 0 |
| gap: pd | 22 | 7 |
| level trim past COLOUR LEVEL's range | 10 | 0 |
| gap: filter2 | 10 | 0 |
| gap: ring | 9 | 5 |
| gap: noise-only | 6 | 5 |
| gap: lfo-square | 6 | 3 |
| gap: sub-pitch | 5 | 5 |
| level (note 64) | 1 | 0 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv for the removal PR.
