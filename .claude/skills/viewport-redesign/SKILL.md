---
name: viewport-redesign
description: How the screen is drawn and what it may cost: pages, world faces, the display path. Use when working on a page, a world face, screen drawing or its speed.
---

# viewport-redesign

## Overview

How a page is drawn, what it may cost, and how to try it before it is flashed. What every key, knob and page is now: `docs/KEYMAP.md`,
`docs/CONTROLS.md`, `docs/SCREENS.md` (generated). The budget: `embedded-perf`.

## Display hardware facts (from `docs/HARDWARE_AUDIT.md`)

- **Canvas 960×540 landscape** (panel native 540 columns × 960 rows, MADCTL 0xA0), RGB565
  (COLMOD 0x55). Full screen = 1,036,800 B, so there is **no framebuffer**: `gfx::Canvas`
  rasterizes 20-row strips into `gStrip[960*20]` (38.4 KB, `.dtcm_bss`), split into 32×20 tiles
  (810/frame). A tile whose display list did not move is neither drawn nor hashed; the others are hashed, and only
  what changed is sent (`firmware/src/board/Lcd.cpp`). Another backdrop is a whole new screen: it goes out in pieces of about 24 ms (`kPictureUs`, `main.cpp`).
- **Where the knobs physically are** (stock KiCad, control clarity audit 2026-12-21): the 8 encoders sit 27 mm
  apart, 15 mm above and below the glass, at screen x ≈ 130, 363, 597, 830 px (pitch ≈ 233 px; assumes the panel
  is not mirrored, unconfirmed on the board). The capsules are drawn at 172 + 200·i, up to 58 px off.
- **Controller is Novatek-class, not a true NT35510** (its GRAM caps at 480×864; ours answers `00 80 00`). Do not rely on
  hardware scroll, partial mode or frame-rate registers. There is **no fill/blit engine** and **no TE line**: no vsync, every
  changed pixel crosses the bus.
- **Bus cost:** 3 GPIO stores/pixel (ODR, WR↓, WR↑) ≈ **65 ns ≈ 36 cycles/pixel best case**
  (~15 Mpx/s; contested low figure ~5 Mpx/s, measure with a logic analyser on PD4). Full frame
  ≈ 34 ms bus time, so 30 fps full redraw is impossible; a 32×20 tile ≈ 42 µs; a 60-tile tracker
  step ≈ 2.5 ms; a 458-tile page turn ≈ 19 ms. Wall-clock = bus time ÷ CPU share audio leaves.
- **Offload doesn't pay:** PD4 (WR) has no timer AF; 3-stream DMA is possible but slower and
  would move the strip out of DTCM. Unrolling buys ≈0% (store-path bound). **Eliding the ODR
  store when a pixel repeats** has landed (#82).
- **A page is drawn when `Ui::revision()` moves**, at most every 33 ms. While playing that is once a step (8-10 frames a second)
  unless the page's mode is in `movesBetweenSteps` (`app/Ui.cpp`): a page that moves between steps joins that list, or its
  motion is rough on the board however well it is drawn. Watch it at the board's pace with `tests/build/film` (tests/app/film.cpp);
  the budget test draws 30 frames a second whatever the board would do.
- Mid-pixel preemption by audio is harmless; **no ISR may touch GPIOB or PD2-PD5**.
- Measure every UI change with `Lcd::lastPresentUs` and `tilesSent` (DebugHook mailbox
  `presentUs`), and on the board with playbook step 10.

## What the viewport is now (the redesign)

1. **Home stays the lane grid**, with a permanent line saying what the lane keys currently
   are and why each lane sounds or is silent.
2. **A page is a row of `FOLLY_MODES`** (`app/PanelState.h`); `app/KeyMap.h` says which key opens it.
   The screen names the keys; no stickers or overlays (no hardware changes).
3. **Sound pages are generated from engine descriptors** (`add-a-kernel`), so a new engine
   gets its pages without screen code.
4. **World faces are cheap drawings** (L19): a static frame plus at most about 16 small moving
   marks, redrawn only where they moved. **Effects have places too** (`gfx/scenes/`): FX's three slots each show their
   effect's, and MIX is the paper theatre, its ridges the lanes' real sound (`gfx/scenes/Theatre.h`, `fx/lane/LaneScope.h`).
   What moves answers the sound or the hand, smoothly. Light, motion, neighbours and the checks before a scene goes in: `docs/PLACES.md`.
5. **Eight knobs keep zero-latency eye-to-hand binding**: four top, four bottom, values
   transient while turning.
6. **Face one is played, not read**: it draws the page's state (a EUCLID ring, a phrase roll, a
   world) and moves with the sound; a page that is a blank field with one word is unbuilt. Text
   lists only on SOUNDS, PROJECTS, INFO. An empty state names, in normal ink, the key that fixes it.
7. **One colour language**: global pages take the worlds' warm palette from the one table in
   `Screen.cpp`; a lane's colour means the same thing on every page, and so does a name column.

## Architecture

- **`app/UiFrameState.h` is a read-only copy** of what the interrupt moves, filled once a frame by `Ui::frame()`. A page reads
  it and a `const Ui&`, never the engine. It grows by exactly what a page needs.
- **A page is one file in `gfx/pages/`**, plain functions over `gfx::Canvas` (a display list, no allocation, the same on the board
  and in the browser). What pages share is in `Page.h`; scenes share `gfx/scenes/Shapes.h`; a large local array is `gfx/WaveScratch.h`'s.
- **Few tiles a frame**: motion in one place, large flat fills, nothing across the whole canvas. No SDRAM framebuffer: the bus is
  the bottleneck, and it would push the sampler's data out of the cache.

## Budgets the CI checks

- **Tiles per frame are budgeted per view**, counted while playing, with frames caused by a key press exempt
  (`docs/LEDGER.md`, "Screens"; ratcheted down only). A picture should stay under 33 ms, one frame: `board::Lcd` ends
  a longer one at about 24 ms and the next goes on from there, which hides a rare peak and makes a page that is always over drag. A slide from place to place holds its
  first recording and moves only the edge (`Canvas::hold`).
- **The LCD pixel stream is a golden**: a host build of `Lcd` against a fake bus records
  `(window, pixels)`; a display-path change that alters it is a behaviour change.
- A changed screen is a deliberate pixel change: regenerate, say why in the pull request,
  review the PGM diff (`verify-and-ship`).
- A new or changed knob shows up in `docs/CONTROLS.md` (`ctest -R controls`); a blank or unexplained greyed knob
  fails unless already listed (`tests/app/golden/controls_blank.txt`, which only shrinks).

## Feedback loop

1. Try the shape and its motion in the **browser** build, or film it: `tests/build/film`.
2. Count its tiles (`ctest -R screen_budget`). Over budget: a smaller moving part, not a bigger budget.
3. Regenerate the golden, look at the diff, ship one concept per PR. On the board, `NEMDIAG.TXT` has the times
   (`lcd_present_us_max`, `frame_us_max`).
