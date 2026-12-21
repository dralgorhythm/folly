# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 136 of 297 presets pass (46%)**, card files and built-in presets together. Strict: 132. Wide envelope: 155. Factory lanes: 40 of 42. Waived by a listening call: 12.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 29 | 29 | 30 |
| presets2 | 37 | 12 | 11 | 12 |
| synthwave | 19 | 10 | 10 | 13 |
| techno | 16 | 12 | 12 | 14 |
| synthpop | 12 | 8 | 8 | 10 |
| trance | 11 | 6 | 6 | 8 |
| ebm | 10 | 6 | 6 | 7 |
| royksopp | 19 | 13 | 13 | 14 |
| delerium | 12 | 9 | 9 | 10 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 28 | 26 | 34 |
| builtin | 3 | 3 | 2 | 3 |
| factory | 42 | 40 | 29 | 40 |

## What blocks the 161 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| envelope (note 40) | 60 | 24 |
| spectrum p95 (note 64) | 53 | 6 |
| spectrum mean (note 64) | 44 | 0 |
| spectrum mean (note 40) | 42 | 2 |
| spectrum p95 (note 40) | 41 | 1 |
| envelope (note 64) | 19 | 2 |
| gap: grit | 18 | 10 |
| gap: osc2-interval | 17 | 14 |
| gap: pd | 12 | 7 |
| gap: filter2 | 10 | 6 |
| gap: ring | 9 | 9 |
| gap: noise-only | 6 | 6 |
| gap: sub-pitch | 5 | 5 |
| level (note 64) | 3 | 0 |
| level (note 40) | 3 | 0 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv (factory lanes: firmware/src/app/FactoryPrism.h).
