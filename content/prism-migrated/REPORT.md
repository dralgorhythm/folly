# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 138 of 297 presets pass (46%)**, card files and built-in presets together. Strict: 133. Wide envelope: 158. Factory lanes: 40 of 42. Waived by a listening call: 12.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 30 | 29 | 30 |
| presets2 | 37 | 12 | 11 | 12 |
| synthwave | 19 | 10 | 10 | 14 |
| techno | 16 | 12 | 12 | 14 |
| synthpop | 12 | 9 | 9 | 11 |
| trance | 11 | 6 | 6 | 8 |
| ebm | 10 | 6 | 6 | 7 |
| royksopp | 19 | 13 | 13 | 15 |
| delerium | 12 | 9 | 9 | 10 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 28 | 26 | 34 |
| builtin | 3 | 3 | 2 | 3 |
| factory | 42 | 40 | 29 | 40 |

## What blocks the 159 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| envelope (note 40) | 66 | 25 |
| spectrum p95 (note 64) | 59 | 6 |
| spectrum mean (note 40) | 52 | 2 |
| spectrum p95 (note 40) | 51 | 1 |
| spectrum mean (note 64) | 50 | 0 |
| envelope (note 64) | 19 | 1 |
| gap: grit | 18 | 12 |
| gap: pd | 12 | 8 |
| gap: filter2 | 10 | 6 |
| gap: ring | 9 | 9 |
| gap: noise-only | 6 | 6 |
| gap: sub-pitch | 5 | 5 |
| level (note 64) | 3 | 0 |
| level (note 40) | 3 | 0 |
| gap: osc2-interval | 1 | 1 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv (factory lanes: firmware/src/app/FactoryPrism.h).
