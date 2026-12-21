# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 47 of 297 presets pass (16%)**, card files and built-in presets together. Strict: 47. Wide envelope: 57. Factory lanes: 26 of 42.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 16 | 16 | 17 |
| presets2 | 37 | 2 | 2 | 3 |
| synthwave | 19 | 2 | 2 | 2 |
| techno | 16 | 4 | 4 | 5 |
| synthpop | 12 | 2 | 2 | 2 |
| trance | 11 | 1 | 1 | 1 |
| ebm | 10 | 3 | 3 | 4 |
| royksopp | 19 | 3 | 3 | 3 |
| delerium | 12 | 1 | 1 | 1 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 11 | 11 | 16 |
| builtin | 3 | 2 | 2 | 3 |
| factory | 42 | 26 | 26 | 29 |

## What blocks the 250 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| gap: bank | 91 | 57 |
| envelope (note 40) | 60 | 9 |
| spectrum p95 (note 64) | 58 | 3 |
| spectrum p95 (note 40) | 57 | 2 |
| spectrum mean (note 64) | 56 | 4 |
| spectrum mean (note 40) | 50 | 0 |
| envelope (note 64) | 47 | 2 |
| gap: osc2-interval | 41 | 11 |
| gap: grit | 25 | 6 |
| gap: pd | 22 | 7 |
| level trim past COLOUR LEVEL's range | 15 | 0 |
| gap: filter2 | 10 | 0 |
| gap: ring | 9 | 5 |
| gap: sub-pitch | 7 | 7 |
| gap: lfo-square | 7 | 4 |
| gap: noise-only | 6 | 5 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv for the removal PR.
