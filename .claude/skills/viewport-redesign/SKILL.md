---
name: viewport-redesign
description: Method and budgets for Nemesis's screen on the Novatek-class 540×960 panel — lane-grid home, 3×3 pages, cheap world faces, the dirty-tile display path. Use when working on screen rendering, the UI view-model, display-path performance, or a page or world face.
---

# viewport-redesign

## Overview

Turns the "play over telemetry" UI research into a working method: a calm, audio-reactive
vector canvas that renders cheaply via bounded partial updates and prototypes in the
browser before it flashes. Reads alongside `docs/UI_CONCEPT.md`,
the history in `docs/archive/` (pre-redesign plans), and (for the budget) the
`embedded-perf` skill.

## Display hardware facts (from `docs/HARDWARE_AUDIT.md`)

- **Canvas 960×540 landscape** (panel native 540 columns × 960 rows, MADCTL 0xA0), RGB565
  (COLMOD 0x55). Full screen = 1,036,800 B, so there is **no framebuffer**: `gfx::Canvas`
  rasterizes 20-row strips into `gStrip[960*20]` (38.4 KB, `.dtcm_bss`), split into 32×20 tiles
  (810/frame); each tile is FNV-1a hashed and only changed tiles get a window + RAMWR
  (`firmware/src/board/Lcd.cpp`).
- **Where the knobs physically are** (stock KiCad, control clarity audit 2026-12-21): the 8 encoders sit 27 mm
  apart, 15 mm above and below the glass, at screen x ≈ 130, 363, 597, 830 px (pitch ≈ 233 px; assumes the panel
  is not mirrored, unconfirmed on the board). The capsules are drawn at 172 + 200·i, up to 58 px off.
- **Controller is Novatek-class, probably not a true NT35510** (its GRAM caps at 480×864). Do not
  rely on hardware scroll, partial mode or frame-rate registers until the ID (RDID DA00h-DC00h
  over RD/PD3) is read. There is **no fill/blit engine** and **no TE line**: no vsync, every
  changed pixel crosses the bus.
- **Bus cost:** 3 GPIO stores/pixel (ODR, WR↓, WR↑) ≈ **65 ns ≈ 36 cycles/pixel best case**
  (~15 Mpx/s; contested low figure ~5 Mpx/s, measure with a logic analyser on PD4). Full frame
  ≈ 34 ms bus time, so 30 fps full redraw is impossible; a 32×20 tile ≈ 42 µs; a 60-tile tracker
  step ≈ 2.5 ms; a 458-tile page turn ≈ 19 ms. Wall-clock = bus time ÷ CPU share audio leaves.
- **Offload doesn't pay:** PD4 (WR) has no timer AF; 3-stream DMA is possible but slower and
  would move the strip out of DTCM. Unrolling buys ≈0% (store-path bound). **Eliding the ODR
  store when a pixel repeats** has landed (#82; −33% on flat fills expected, panel tWC still
  unverified on the board). Next (#75): fewer/merged windows, then dirty bounds from the
  display list instead of hashing all 810 tiles (~1.9 ms).
- **A page is drawn when `Ui::revision()` moves**, at most every 33 ms. While playing that is once a step (8-10 frames a second)
  unless the page's mode is in `movesBetweenSteps` (`app/Ui.cpp`): a page that moves between steps joins that list, or its
  motion is rough on the board however well it is drawn. Watch it at the board's pace with `tests/build/film` (tests/app/film.cpp);
  the budget test draws 30 frames a second whatever the board would do.
- Mid-pixel preemption by audio is harmless; **no ISR may touch GPIOB or PD2-PD5**.
- Measure every UI change with `Lcd::lastPresentUs` and `tilesSent` (DebugHook mailbox
  `presentUs`), and on the board with playbook step 10.

## What the viewport is now (the redesign)

The pre-redesign concepts (Voice Body, Tape-Ribbon, Euclidean Constellation, the semiotic-
distortion canvas) are **superseded**; modes, keys and layout now come from the redesign issues
(surface epic, design calls L10 and L19). What carries over:

1. **Home stays the lane grid**, with a permanent line saying what the lane keys currently
   are and why each lane sounds or is silent.
2. **Pages are a 3×3 map**: When (WORLD, SOURCE, STEP) / What (EXCITE, BODY, COLOUR) / Where
   (LISTEN, FX, MIX). The screen names the keys; no stickers or overlays (no hardware changes).
3. **Sound pages are generated from engine descriptors** (`add-a-kernel`), so a new engine
   gets its pages without screen code.
4. **World faces are cheap drawings** (L19): a static frame plus at most about 16 small moving
   marks, redrawn only where they moved. Motion is tied to audio/control state only — no idle
   or decorative animation.
5. **Eight knobs keep zero-latency eye-to-hand binding**: four top, four bottom, values
   transient while turning.
6. **Face one is played, not read**: it draws the page's state (a EUCLID ring, a phrase roll, a
   world) and moves with the sound; a page that is a blank field with one word is unbuilt. Text
   lists only on FX SLOTS, FILE, MEMORY, INFO. An empty state names, in normal ink, the key that fixes it.
7. **One colour language**: global pages take the worlds' warm palette from the one table in
   `Screen.cpp`; a lane's colour means the same thing on every page, and so does a name column.

## Architecture (SOLID, and it must prototype in the browser)

The whole point of the one-codebase/two-targets invariant (see `AGENTS.md`) is that you
iterate shape physics, easing and color in the browser in seconds, then flash. So build
behind clean seams:

- **`UiFrameState` — a read-only snapshot** populated from the sequencer + DSP engine:
  normalized 0..1 param values, active-P-lock bitmasks, voice peak/envelope telemetry,
  playhead positions, active-encoder id, idle timer. The renderer reads *this*, never the
  engine or the `Ui` internals (DIP; falls out of the `ModeController` boundary work).
  It exists as `app/UiFrameState.h` (filled by `Ui::frame()`, read by `gfx::drawScreen`) and
  today holds only what the screen already draws from the interrupt side: the transport
  copy, the eight cells, per-part voices, the degrade level. Grow it per concept, as below.
- **An `IRenderer`/`Canvas` abstraction** with a small, **allocation-free** vector
  primitive set (anti-aliased polylines, arcs, filled polygons, dashed ghost paths,
  inverted pills). One interface; two backends: the STM32 tile-blitter and the browser
  canvas. `gfx/Canvas.*` and `gfx/pages/Page.h` are the starting points; a page is one file in `gfx/pages/`.
- **Rendering strategy:** keep the existing DTCM strip + dirty-tile pipeline. Design visuals so
  that a frame touches **few tiles**: localized motion, large flat fills (repeat-pixel elision),
  no full-canvas animation. A per-frame tile budget (e.g. ≤ 60 tiles ≈ 2.5 ms bus during play)
  is the real constraint, not raster math. No SDRAM framebuffer (it buys nothing while GPIO is
  the bottleneck and pollutes the D-cache the sampler needs).

## Budgets the CI checks

- **Tiles per frame are budgeted per view**, counted while playing, with frames caused by a
  key press exempt. Seeded from today's measured values (PLAY playhead 81, STEP cursor 107,
  tracker 60, FILTER turn 56) and ratcheted down only.
- **Until the display path is split (#124)**, `present()` rasterises and hashes the whole frame
  on every call: about 12 ms on the board whatever changed (estimate, `board-budgets`), plus
  ~50 µs per tile sent. That floor, not the tile count, sets the frame rate today.
- **The LCD pixel stream is a golden**: a host build of `Lcd` against a fake bus records
  `(window, pixels)`; a display-path change that alters it is a behaviour change.
- A changed screen is a deliberate pixel change: regenerate, add a change-manifest line,
  review the PGM diff (`verify-and-ship`).
- A new or changed knob shows up in `docs/CONTROLS.md` (`ctest -R controls`); a blank or unexplained greyed knob
  fails unless already listed (AGENTS.md, "Every control says what it is").

## Feedback loop

1. Prototype the shape/physics/palette for one viewport concept in the **browser** build.
2. Define/extend `UiFrameState` for exactly the inputs it needs (nothing more).
3. Port to the STM32 `Canvas` backend; keep it dirty-rect + allocation-free.
4. Count tiles per frame in the browser/host build (cheap proxy for bus time: ~42 µs/tile),
   then benchmark on the board (`lastPresentUs`, playbook step 10) against the audio deadline;
   confirm zero dropouts while voices stream. If over budget, shrink
   the dirty region or the primitive set, not the audio budget.
5. Regenerate the golden for the changed screen; review the diff; ship one concept per PR.
