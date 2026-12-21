# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 46 of 297 presets pass (15%)**, card files and built-in presets together. Strict: 46. Wide envelope: 60. Factory lanes: 22 of 42.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 14 | 14 | 14 |
| presets2 | 37 | 1 | 1 | 2 |
| synthwave | 19 | 3 | 3 | 3 |
| techno | 16 | 4 | 4 | 6 |
| synthpop | 12 | 3 | 3 | 5 |
| trance | 11 | 1 | 1 | 2 |
| ebm | 10 | 3 | 3 | 4 |
| royksopp | 19 | 4 | 4 | 5 |
| delerium | 12 | 1 | 1 | 1 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 10 | 10 | 15 |
| builtin | 3 | 2 | 2 | 3 |
| factory | 42 | 22 | 22 | 22 |

## What blocks the 251 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| gap: bank | 91 | 42 |
| gap: osc2-interval | 76 | 13 |
| envelope (note 40) | 60 | 9 |
| spectrum p95 (note 64) | 55 | 3 |
| spectrum mean (note 64) | 51 | 4 |
| spectrum p95 (note 40) | 49 | 2 |
| envelope (note 64) | 37 | 0 |
| spectrum mean (note 40) | 37 | 0 |
| gap: grit | 26 | 7 |
| gap: pd | 22 | 1 |
| level trim past COLOUR LEVEL's range | 14 | 0 |
| gap: lfo-amp | 14 | 3 |
| gap: filter2 | 10 | 0 |
| gap: ring | 9 | 1 |
| gap: sub-pitch | 7 | 7 |
| gap: lfo-square | 7 | 2 |
| gap: noise-only | 6 | 5 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv for the removal PR.
