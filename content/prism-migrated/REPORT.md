# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524), on the aligned envelope (rule A: after the attack a 256-sample window takes the best of the 0 and +-128-sample alignments). `strict` is the windows as they fall, no let-off; `aligned` is rule A without the let-off.

**Gate: 145 of 297 presets pass (49%)**, card files and built-in presets together. Strict: 120. Aligned: 143. Factory lanes: 40 of 42.

| source | presets | pass | strict | aligned |
|---|---|---|---|---|
| presets | 59 | 30 | 26 | 30 |
| presets2 | 37 | 12 | 11 | 12 |
| synthwave | 19 | 12 | 10 | 11 |
| techno | 16 | 11 | 10 | 11 |
| synthpop | 12 | 11 | 8 | 10 |
| trance | 11 | 6 | 5 | 6 |
| ebm | 10 | 6 | 5 | 6 |
| royksopp | 19 | 11 | 9 | 11 |
| delerium | 12 | 9 | 8 | 9 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 34 | 26 | 34 |
| builtin | 3 | 3 | 2 | 3 |
| factory | 42 | 40 | 26 | 40 |

## What blocks the 152 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| spectrum p95 (note 64) | 61 | 6 |
| spectrum mean (note 64) | 54 | 0 |
| spectrum mean (note 40) | 46 | 2 |
| spectrum p95 (note 40) | 44 | 2 |
| envelope (note 40) | 34 | 8 |
| envelope (note 64) | 23 | 3 |
| gap: osc2-interval | 16 | 13 |
| gap: grit | 16 | 8 |
| level trim past COLOUR LEVEL's range | 14 | 0 |
| gap: pd | 12 | 7 |
| gap: filter2 | 10 | 6 |
| gap: ring | 9 | 9 |
| gap: noise-only | 6 | 6 |
| gap: sub-pitch | 5 | 5 |
| level (note 64) | 1 | 0 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv (factory lanes: firmware/src/app/FactoryPrism.h).
