# CATHODE -> PRISM bulk migration

Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed (reported, not counted).

**Gate: 39 of 297 presets pass (13%)**, card files and built-in presets together. Strict: 39. Wide envelope: 49. Factory lanes: 16 of 42.

| source | presets | pass | strict | wide |
|---|---|---|---|---|
| presets | 59 | 14 | 14 | 15 |
| presets2 | 37 | 1 | 1 | 2 |
| synthwave | 19 | 0 | 0 | 0 |
| techno | 16 | 4 | 4 | 5 |
| synthpop | 12 | 1 | 1 | 1 |
| trance | 11 | 1 | 1 | 1 |
| ebm | 10 | 3 | 3 | 3 |
| royksopp | 19 | 3 | 3 | 4 |
| delerium | 12 | 0 | 0 | 0 |
| voice | 2 | 0 | 0 | 0 |
| candidates | 97 | 11 | 11 | 16 |
| builtin | 3 | 1 | 1 | 2 |
| factory | 42 | 16 | 16 | 16 |

## What blocks the 258 failing presets

A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.

| cause | presets | alone |
|---|---|---|
| gap: bank | 91 | 42 |
| gap: osc2-interval | 76 | 13 |
| spectrum p95 (note 64) | 69 | 3 |
| spectrum p95 (note 40) | 66 | 2 |
| spectrum mean (note 64) | 62 | 4 |
| envelope (note 40) | 59 | 6 |
| spectrum mean (note 40) | 55 | 0 |
| envelope (note 64) | 49 | 1 |
| gap: grit | 26 | 7 |
| gap: pd | 22 | 1 |
| level trim past COLOUR LEVEL's range | 19 | 0 |
| gap: lfo-amp | 14 | 3 |
| gap: filter2 | 10 | 0 |
| gap: ring | 9 | 1 |
| gap: sub-pitch | 7 | 7 |
| gap: lfo-square | 7 | 2 |
| gap: noise-only | 6 | 5 |

Files: 294 PRISM presets written under content/prism-migrated/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are rows only: their PRISM values are in report.tsv for the removal PR.
