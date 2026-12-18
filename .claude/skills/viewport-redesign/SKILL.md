---
name: viewport-redesign
description: Method for evolving Nemesis's central viewport into a play-first, vector instrument canvas on the Novatek-class 540×960 panel. Use when working on screen rendering, the UI view-model, dirty-rect/vector drawing, or turning the play-over-telemetry UI research into shippable firmware.
---

# viewport-redesign

## Overview

Turns the "play over telemetry" UI research into a working method: a calm, audio-reactive
vector canvas that renders cheaply via bounded partial updates and prototypes in the
browser before it flashes. Reads alongside `docs/UI_CONCEPT.md`,
`docs/FIRMWARE_UI_PLAN.md`, `docs/UX_REVIEW*.md`, and (for the budget) the
`embedded-perf` skill.

## Display hardware facts (from `docs/HARDWARE_AUDIT.md`)

- **Canvas 960×540 landscape** (panel native 540 columns × 960 rows, MADCTL 0xA0), RGB565
  (COLMOD 0x55). Full screen = 1,036,800 B, so there is **no framebuffer**: `gfx::Canvas`
  rasterizes 20-row strips into `gStrip[960*20]` (38.4 KB, `.dtcm_bss`), split into 32×20 tiles
  (810/frame); each tile is FNV-1a hashed and only changed tiles get a window + RAMWR
  (`firmware/src/board/Lcd.cpp`).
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
- Mid-pixel preemption by audio is harmless; **no ISR may touch GPIOB or PD2-PD5**.
- Measure every UI change with `Lcd::lastPresentUs` and `tilesSent` (DebugHook mailbox
  `presentUs`), and on the board with playbook step 10.

## Design principles (what the viewport should become)

1. **Semiotic distortion over clinical telemetry** — one living shape that bends/splits/
   fractures as knobs move, not a grid of numeric plots. Numbers stay quietly in the
   strips or appear transiently while turning.
2. **Zero-latency eye-to-hand binding** — keep the 4-top/4-bottom knob strips; give each
   knob column a distinct, colorblind-safe accent echoed in the central geometry. (Avoids
   the OP-XY monochrome regression and Torso S-4 dark-room contrast loss.)
3. **Living state & P-lock transparency** — animate real modulation/envelopes onto the
   shape; show per-step P-locks as high-contrast strip inversion + ghost-silhouette
   deltas. Motion is tied to audio/control state only — **no idle/decorative animation**
   (it wastes GPIO bandwidth and CPU).
4. **Progressive disclosure & contextual zoom** — calm canvas by default; magnify detail
   only while an encoder is actively turned/pressed. Keep the utilitarian escape hatches
   (sample audition, record time/bar counter, one-button tracker).
5. **Expressive tactile detents** — pair shape morphing with musical quantizing
   (octaves, ratios, Euclidean sweet spots), while leaving continuous sweeps default.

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
  canvas. `gfx/Canvas.*` and `gfx/Screen.cpp` are the starting points.
- **Rendering strategy:** keep the existing DTCM strip + dirty-tile pipeline. Design visuals so
  that a frame touches **few tiles**: localized motion, large flat fills (repeat-pixel elision),
  no full-canvas animation. A per-frame tile budget (e.g. ≤ 60 tiles ≈ 2.5 ms bus during play)
  is the real constraint, not raster math. No SDRAM framebuffer (it buys nothing while GPIO is
  the bottleneck and pollutes the D-cache the sampler needs).

## Incremental rollout (highest-leverage first, each shippable)

1. Four-column color binding across the existing strips + Elektron-style P-lock inversion.
2. Unified **"Voice Body"** synth canvas with P-lock ghost silhouettes + optional
   oscilloscope overlay.
3. Auto-zooming **Tape-Ribbon** sampler with capture counter + auditioning.
4. Radial **Euclidean Constellation** + hold-to-peek signal-flow hub as performance
   companions to the tracker.

Each ships behind the golden gate: a new/changed screen is a deliberate pixel change
(`DBOY_UPDATE_GOLDEN=1`, reviewed PGM diff — see `verify-and-ship`), never a silent one.

## Feedback loop

1. Prototype the shape/physics/palette for one viewport concept in the **browser** build.
2. Define/extend `UiFrameState` for exactly the inputs it needs (nothing more).
3. Port to the STM32 `Canvas` backend; keep it dirty-rect + allocation-free.
4. Count tiles per frame in the browser/host build (cheap proxy for bus time: ~42 µs/tile),
   then benchmark on the board (`lastPresentUs`, playbook step 10) against the audio deadline;
   confirm zero dropouts while voices stream. If over budget, shrink
   the dirty region or the primitive set, not the audio budget.
5. Regenerate the golden for the changed screen; review the diff; ship one concept per PR.
