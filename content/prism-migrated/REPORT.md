# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 155 of 297 presets pass (52%)**, card files and built-in presets together. Strict: 147. Wide envelope: 165. Factory lanes: 42 of 42. Waived by a listening call: 18.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 33 | 31 | 32 |
| presets2 | 37 | 14 | 13 | 14 |
| synthwave | 19 | 12 | 11 | 14 |
| techno | 16 | 14 | 13 | 14 |
| synthpop | 12 | 11 | 11 | 11 |
| trance | 11 | 8 | 8 | 8 |
| ebm | 10 | 7 | 7 | 7 |
| royksopp | 19 | 14 | 14 | 16 |
| delerium | 12 | 9 | 9 | 10 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 30 | 28 | 36 |
| builtin | 3 | 3 | 2 | 3 |
| factory | 42 | 42 | 29 | 40 |

## What blocks the 142 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| spectrum p95 (note 64) | 62 | 6 |
| envelope (note 40) | 62 | 20 |
| spectrum mean (note 40) | 56 | 2 |
| spectrum p95 (note 40) | 56 | 1 |
| spectrum mean (note 64) | 53 | 0 |
| envelope (note 64) | 21 | 2 |
| gap: grit | 14 | 8 |
| gap: pd | 12 | 8 |
| gap: filter2 | 10 | 6 |
| gap: sub-pitch | 5 | 5 |
| level (note 64) | 3 | 0 |
| level (note 40) | 3 | 0 |
| gap: ring | 1 | 1 |
| gap: osc2-interval | 1 | 1 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv (factory lanes: firmware/src/app/FactoryPrism.h).
