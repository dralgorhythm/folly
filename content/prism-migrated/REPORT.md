# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 65 of 297 presets pass (22%)**, card files and built-in presets together. Strict: 64. Wide envelope: 79. Factory lanes: 26 of 42.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 18 | 18 | 19 |
| presets2 | 37 | 5 | 5 | 5 |
| synthwave | 19 | 5 | 5 | 5 |
| techno | 16 | 5 | 5 | 7 |
| synthpop | 12 | 4 | 4 | 6 |
| trance | 11 | 1 | 1 | 2 |
| ebm | 10 | 3 | 3 | 4 |
| royksopp | 19 | 5 | 5 | 6 |
| delerium | 12 | 1 | 1 | 3 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 16 | 15 | 19 |
| builtin | 3 | 2 | 2 | 3 |
| factory | 42 | 26 | 26 | 29 |

## What blocks the 232 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| gap: bank | 92 | 58 |
| envelope (note 40) | 58 | 13 |
| spectrum p95 (note 64) | 42 | 3 |
| gap: osc2-interval | 40 | 10 |
| envelope (note 64) | 38 | 3 |
| spectrum p95 (note 40) | 36 | 2 |
| spectrum mean (note 64) | 31 | 0 |
| gap: grit | 25 | 6 |
| spectrum mean (note 40) | 25 | 0 |
| gap: pd | 22 | 7 |
| gap: filter2 | 10 | 0 |
| level trim past COLOUR LEVEL's range | 9 | 0 |
| gap: ring | 9 | 5 |
| gap: noise-only | 6 | 5 |
| gap: lfo-square | 6 | 3 |
| gap: sub-pitch | 5 | 5 |
| level (note 64) | 1 | 0 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv for the removal PR.
