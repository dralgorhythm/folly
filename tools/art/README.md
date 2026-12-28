# The backdrop art loop

Each round goes **source → bake → firmware preview → checks → review.**

1. **Source.** Either a painter here (deterministic, built on `pk.py`, a 16-colour indexed painter on the 320x180 art grid), or any outside image reduced by
   `prep.py SRC OUT.png` (16:9 crop, area-average to the grid, ≤16 colours or a `--palette` of hex codes, lone pixels cleaned). Keep the world's anchors where its face draws (`worlds/<World>Face.cpp`).
   An outside picture that nearly works can be fixed rather than redrawn: `lift_bed.py` and `desert.py` did Sandpile's, `late_light.py` lit three again.
2. **Bake.** `tools/bake_backdrop.py` is the format's gate: 960x540, ≤16 exact RGB565 colours, ≤40 KB stored.
3. **Preview.** `preview.py WORLD SRC.png OUT` draws the WORLD page with the firmware's own raster (`render_screens`,
   live marks and frame included): judge that, never the bare backdrop.
4. **Checks.** `qc.py WORLD SRC.png` has the art rules the bake tool can't see. It knows the anchors of `fireflies` and `sandpile`; add a row to its `LIVE` for another world.

   | Check | Rule | Why |
   |---|---|---|
   | confetti | lone art pixels outside a dither pattern < 1% | speckle reads as noise at 3 px, not texture |
   | value range | the screen spans > 0.25 luminance (p5..p95) | a scene needs a light mass and a dark mass |
   | mark contrast | live mark vs backdrop round its anchors > 0.15 | the world, not the scenery, must read first |
   | busyness | mean neighbour step < 0.06 | calm ground for moving marks |
5. **Review** side by side with today's, on the device render. What a place shares with its neighbours, its light, its motion and the checks before it goes in: `docs/PLACES.md`.

People and animals come from `people.py`, `pets.py`, `gecko.py`, `ball_python.py`, `birds.py` and `animals.py`, never from a painter's own shapes: `docs/PEOPLE.md`.
Plants of Minnesota are in `plants.py`; paint them before `birds.settle()`, which has the last word on the colours.

The frame floats, so compose all 540 rows, with the interesting parts between and below the capsules. The live layer's colours are fixed in the face code: a palette that moves far from them needs the face's colours retuned in the same change.

Landing a new backdrop changes its page's screen goldens; `tests/board/backdrops/frames.txt` only for the five pictures
listed in it (`tests/board/test_backdrop.cpp` holds the raster to them). Copy the baked `.nbd` to `tests/board/backdrops/<world>.nbd`.
