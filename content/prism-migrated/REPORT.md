# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 101 of 297 presets pass (34%)**, card files and built-in presets together. Strict: 100. Wide envelope: 120. Factory lanes: 26 of 42.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 21 | 21 | 22 |
| presets2 | 37 | 7 | 7 | 7 |
| synthwave | 19 | 11 | 11 | 11 |
| techno | 16 | 9 | 9 | 11 |
| synthpop | 12 | 8 | 8 | 10 |
| trance | 11 | 2 | 2 | 3 |
| ebm | 10 | 5 | 5 | 6 |
| royksopp | 19 | 9 | 9 | 11 |
| delerium | 12 | 7 | 7 | 9 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 20 | 19 | 27 |
| builtin | 3 | 2 | 2 | 3 |
| factory | 42 | 26 | 26 | 29 |

## What blocks the 196 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| envelope (note 40) | 84 | 17 |
| spectrum p95 (note 64) | 73 | 5 |
| spectrum p95 (note 40) | 63 | 2 |
| spectrum mean (note 64) | 61 | 0 |
| spectrum mean (note 40) | 56 | 0 |
| envelope (note 64) | 47 | 3 |
| gap: grit | 22 | 13 |
| gap: osc2-interval | 18 | 15 |
| level trim past COLOUR LEVEL's range | 14 | 0 |
| gap: pd | 12 | 7 |
| gap: filter2 | 10 | 6 |
| gap: ring | 9 | 9 |
| gap: noise-only | 6 | 5 |
| gap: lfo-square | 6 | 4 |
| gap: sub-pitch | 5 | 5 |
| level (note 64) | 1 | 0 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv (factory lanes: firmware/src/app/FactoryPrism.h).
