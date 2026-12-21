# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 177 of 297 presets pass (60%)**, card files and built-in presets together. Strict: 169. Wide envelope: 184. Factory lanes: 42 of 42. Waived by a listening call: 18.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 35 | 32 | 34 |
| presets2 | 37 | 18 | 17 | 18 |
| synthwave | 19 | 15 | 14 | 14 |
| techno | 16 | 15 | 14 | 14 |
| synthpop | 12 | 11 | 11 | 11 |
| trance | 11 | 9 | 9 | 9 |
| ebm | 10 | 7 | 7 | 8 |
| royksopp | 19 | 15 | 15 | 16 |
| delerium | 12 | 9 | 9 | 10 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 40 | 39 | 47 |
| builtin | 3 | 3 | 2 | 3 |
| factory | 42 | 42 | 29 | 40 |

## What blocks the 120 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| spectrum p95 (note 64) | 43 | 6 |
| envelope (note 40) | 38 | 15 |
| spectrum mean (note 64) | 37 | 0 |
| spectrum mean (note 40) | 37 | 0 |
| spectrum p95 (note 40) | 36 | 2 |
| gap: stack | 28 | 27 |
| envelope (note 64) | 12 | 3 |
| gap: grit | 10 | 7 |
| gap: filter2 | 8 | 6 |
| level (note 40) | 1 | 0 |
| gap: ring | 1 | 1 |
| gap: osc2-interval | 1 | 1 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv (factory lanes: firmware/src/app/FactoryPrism.h).
