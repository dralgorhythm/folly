# The backdrop art loop

World backdrops are pictures, so "the tests pass" says nothing about whether they are good. This loop makes each round
cheap and checkable: **source → art grid → bake → firmware preview → checks → review → next round.**

1. **Source.** Either a painter here (`fireflies.py`, `sandpile.py`: deterministic, built on `pk.py`, a 16-colour indexed
   painter on the 320x180 art grid), or any outside image (Gemini, a sketch) reduced by
   `prep.py SRC OUT.png` (16:9 crop, area-average to the grid, ≤16 colours or a `--palette` of hex codes, lone pixels cleaned). Every painter keeps the world's anchors where its face draws (`worlds/<World>Face.cpp`).
2. **Bake.** `tools/bake_backdrop.py` is the format's gate: 960x540, ≤16 exact RGB565 colours, ≤40 KB stored.
3. **Preview.** `preview.py WORLD SRC.png OUT` draws the WORLD page with the firmware's own raster (`render_screens`,
   live marks and frame included): judge that, never the bare backdrop.
4. **Checks.** `qc.py WORLD SRC.png`: the art rules the bake tool can't see.

   | Check | Rule | Why |
   |---|---|---|
   | confetti | lone art pixels outside a dither < 1% | speckle reads as noise at 3 px, not texture |
   | value range | visible window (y 86-454) spans > 0.25 luminance | a scene needs a light mass and a dark mass |
   | mark contrast | live mark vs backdrop round its anchors > 0.15 | the world, not the scenery, must read first |
   | busyness | mean neighbour step < 0.06 | calm ground for moving marks |
5. **Review** against the brief (research/instrument-design.md "The sound we are going for"; STYLE.md in the visual
   package), side by side with today's, on the device render.

Composition rules learnt in v1: the frame's bars are opaque today, so only y 86-454 shows (compose there, keep the
edges tolerable if the bars float later); the live layer's colours are fixed in the face code, so a palette that moves
far from them (e.g. a pink desert under orange clay dunes) needs the face's colours retuned in the same change.

Landing a new backdrop changes the WORLD screen goldens and `tests/board/backdrops/frames.txt`, which are hot files:
take an integrator slot, then copy the baked `.nbd` to `tests/board/backdrops/<world>.nbd` and the card set.
