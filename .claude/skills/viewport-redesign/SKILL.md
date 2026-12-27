---
name: viewport-redesign
description: How the screen is drawn and what it may cost: pages, world faces, the display path. Use when working on a page, a world face, screen drawing or its speed.
---

# viewport-redesign

What every key, knob and page is now: `docs/KEYMAP.md`, `docs/CONTROLS.md`, `docs/SCREENS.md` (generated). What the panel and its bus can do, with times: `docs/HARDWARE_AUDIT.md`, "Display".

## How a picture reaches the glass

- **960×540 landscape, RGB565, no framebuffer.** `gfx::Canvas` is a display list, drawn in strips of 20 rows and split into 32×20 tiles (810 a frame). A tile whose
  shapes did not move is neither drawn nor hashed; of the others, only what changed is sent (`board/Lcd.cpp`).
- **The bus is the limit:** a tile takes about 42 us, a page turn of 458 tiles 19 ms, the whole screen 34 ms, more under a dense song. No DMA, unrolling or framebuffer helps.
- **A picture over 33 ms drags.** `board::Lcd` ends a longer one at about 29 ms (`kPictureUs`, `main.cpp`) and the next goes on from there. That hides a rare peak, such as a new backdrop, not a page that is always over.
- **A page is drawn when `Ui::revision()` moves**, at most every 33 ms. While playing that is once a step (8 to 10 frames a second)
  unless its mode is in `movesBetweenSteps` (`app/Ui.cpp`). A page that moves between steps joins that list, or its motion is rough on the board. `tests/build/film` shows it at the board's pace; the budget test draws 30 frames a second whatever the board would do.
- **The knobs** sit above and below the glass at x of about 130, 363, 597 and 830 px (from the stock PCB). The capsules are drawn at 172 + 200·i, up to 58 px off.

## What a page is

- **One file in `gfx/pages/`**, plain functions over `gfx::Canvas`, no allocation, the same on the board and in the browser. It reads `app/UiFrameState.h`, a copy of what the interrupt moves
  (it grows by exactly what a page needs), filled once a frame, and a `const Ui&`, never the engine. What pages share is in `Page.h`; scenes share `gfx/scenes/Shapes.h`; a large local array is `gfx/WaveScratch.h`'s.
- **A row of `FOLLY_MODES`** (`app/PanelState.h`). `app/KeyMap.h` says which key opens it. An engine's pages come from its descriptor (`add-a-kernel`), with no screen code.
- **Its first face is played, not read:** it draws the page's state (a EUCLID ring, a phrase roll, a world) and moves with the sound. Text
  lists only on SOUNDS, PROJECTS and INFO. An empty state names, in normal ink, the key that fixes it. The screen names the keys: no stickers, no overlays.
- **Home stays the lane grid**, with a line that says what the lane keys are and why each lane sounds or is silent.
- **Knobs answer the hand at once:** four top, four bottom, values shown while turning.
- **World faces are cheap:** a static frame and about 16 small moving marks at most, redrawn only where they moved. Effects have places too (`gfx/scenes/`). Light, motion, neighbours and the checks for a scene: `docs/PLACES.md`.
- **One colour language:** the shared colours are in `gfx/pages/Page.h`; a lane's colour means the same on every page.

## What CI holds

- **Tiles per frame, per view**, while playing, without the frame of a key press (`docs/LEDGER.md`, "Screens"; the test `screen_budget`). Over budget: a smaller moving part, not a bigger budget. Keep motion in one place and
  fills large and flat. A slide from place to place holds its first recording and moves only the edge (`Canvas::hold`).
- **The LCD's pixel stream is a golden:** a change to the display path that alters it changes behaviour.
- **A changed screen** has its golden written again and the reason in the pull request (`verify-and-ship`).
- **A knob** shows up in `docs/CONTROLS.md` (the test `controls`). A blank or unexplained greyed one fails unless it is in `tests/app/golden/controls_blank.txt`, which only shrinks.

On the board, `NEMDIAG.TXT` has the slowest frame (`lcd_present_us_max`).
