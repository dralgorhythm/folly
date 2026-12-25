# The backdrop art loop

World backdrops are pictures, so "the tests pass" says nothing about whether they are good. This loop makes each round
cheap and checkable: **source → art grid → bake → firmware preview → checks → review → next round.**

1. **Source.** Either a painter here (`fireflies.py`, `ringing.py`: deterministic, built on `pk.py`, a 16-colour indexed
   painter on the 320x180 art grid), or any outside image (Gemini, a sketch) reduced by
   `prep.py SRC OUT.png` (16:9 crop, area-average to the grid, ≤16 colours or a `--palette` of hex codes, lone pixels cleaned). Every painter keeps the world's anchors where its face draws (`worlds/<World>Face.cpp`).
   An outside picture that nearly works can be fixed rather than redrawn: `lift_bed.py` is Sandpile's (a pale bed under
   the dunes, the hopper's wire), and `desert.py` takes its painted fence away and paints the lizard's rock.
   `late_light.py` lit Traffic, the Loom and the desert's sky again without moving anything; Ringing's village is painted whole by `ringing.py`.
2. **Bake.** `tools/bake_backdrop.py` is the format's gate: 960x540, ≤16 exact RGB565 colours, ≤40 KB stored.
3. **Preview.** `preview.py WORLD SRC.png OUT` draws the WORLD page with the firmware's own raster (`render_screens`,
   live marks and frame included): judge that, never the bare backdrop.
4. **Checks.** `qc.py WORLD SRC.png`: the art rules the bake tool can't see.

   | Check | Rule | Why |
   |---|---|---|
   | confetti | lone art pixels outside a dither pattern < 1% | speckle reads as noise at 3 px, not texture |
   | value range | the screen spans > 0.25 luminance (p5..p95) | a scene needs a light mass and a dark mass |
   | mark contrast | live mark vs backdrop round its anchors > 0.15 | the world, not the scenery, must read first |
   | busyness | mean neighbour step < 0.06 | calm ground for moving marks |
5. **Review** against the brief (docs/DESIGN.md 16.11: the three poles), side by side with today's, on the device render.

What a place shares with its neighbours (the lighthouse, the tower, the cabin), its light and its motion: docs/PLACES.md.
People and animals come from `people.py`, `pets.py` and `lizard.py`, never from a painter's own shapes: docs/PEOPLE.md says who our people are and how one is built.

Composition rules learnt: the frame floats (U05), so compose all 540 rows, with the interesting parts between and below
the capsules; the live layer's colours are fixed in the face code, so a palette that moves
far from them (e.g. a pink desert under orange clay dunes) needs the face's colours retuned in the same change.

Landing a new backdrop changes its page's screen goldens; `tests/board/backdrops/frames.txt` only for the five pictures
listed in it (`tests/board/test_backdrop.cpp` holds the raster to them). Copy the baked `.nbd` to `tests/board/backdrops/<world>.nbd` and the card set.
