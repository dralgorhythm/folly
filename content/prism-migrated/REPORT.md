# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 222 of 297 presets pass (75%)**, card files and built-in presets together. Strict: 214. Wide envelope: 231. Factory lanes: 42 of 42. Waived by a listening call: 18.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 48 | 45 | 51 |
| presets2 | 37 | 27 | 26 | 28 |
| synthwave | 19 | 15 | 14 | 14 |
| techno | 16 | 15 | 14 | 14 |
| synthpop | 12 | 11 | 11 | 11 |
| trance | 11 | 9 | 9 | 9 |
| ebm | 10 | 7 | 7 | 8 |
| royksopp | 19 | 16 | 16 | 16 |
| delerium | 12 | 12 | 12 | 12 |
| voice | 2 | 1 | 1 | 2 |
| candidates | 97 | 58 | 57 | 63 |
| builtin | 3 | 3 | 2 | 3 |
| factory | 42 | 42 | 29 | 40 |

## What blocks the 75 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| envelope (note 40) | 39 | 18 |
| spectrum p95 (note 64) | 36 | 7 |
| spectrum p95 (note 40) | 33 | 1 |
| spectrum mean (note 40) | 28 | 0 |
| spectrum mean (note 64) | 23 | 0 |
| envelope (note 64) | 15 | 3 |
| gap: stack | 6 | 6 |
| level (note 40) | 1 | 0 |
| level (note 64) | 1 | 0 |
| gap: ring | 1 | 1 |
| gap: osc2-interval | 1 | 1 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv (factory lanes: firmware/src/app/FactoryPrism.h).
