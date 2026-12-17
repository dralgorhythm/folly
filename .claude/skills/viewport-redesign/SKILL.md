---
name: viewport-redesign
description: Method for evolving Nemesis's central viewport into a play-first, vector instrument canvas on the NT35510. Use when working on screen rendering, the UI view-model, dirty-rect/vector drawing, or turning the play-over-telemetry UI research into shippable firmware.
---

# viewport-redesign

## Overview

Turns the "play over telemetry" UI research into a working method: a calm, audio-reactive
vector canvas that renders cheaply via bounded partial updates and prototypes in the
browser before it flashes. Reads alongside `docs/UI_CONCEPT.md`,
`docs/FIRMWARE_UI_PLAN.md`, `docs/UX_REVIEW*.md`, and (for the budget) the
`embedded-perf` skill.

> **Hardware-report-dependent — parked until verified.** Exact NT35510 framebuffer pixel
> format, measured GPIO pixel throughput (pixels/ms), and confirmed GRAM partial-window
> command sequencing are **assumptions from the research doc, not measured facts**. Where
> this skill gives a number (e.g. ~1.04 MB full-screen RGB565, ~33.6 KB per knob cell),
> treat it as provisional and re-confirm against the hardware report + a board benchmark
> before building on it.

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
- **An `IRenderer`/`Canvas` abstraction** with a small, **allocation-free** vector
  primitive set (anti-aliased polylines, arcs, filled polygons, dashed ghost paths,
  inverted pills). One interface; two backends: the STM32 tile-blitter and the browser
  canvas. `gfx/Canvas.*` and `gfx/Screen.cpp` are the starting points.
- **Rendering strategy:** strict **dirty-rectangle** GRAM updates (redraw only the knob
  cell / shape region that changed), rasterized into a small **SRAM scratch buffer** —
  **not** a 1 MB framebuffer in SDRAM (that contends with sample streaming; see
  `embedded-perf`). Blast only dirty scanlines over the GPIO bus.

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
4. Benchmark the partial-window write on the board against the audio deadline
   (`embedded-perf`); confirm zero dropouts while voices stream. If over budget, shrink
   the dirty region or the primitive set, not the audio budget.
5. Regenerate the golden for the changed screen; review the diff; ship one concept per PR.
