---
name: solid-refactor
description: How this repo restructures code without changing behaviour. Use when splitting a big class or interface, replacing switches with tables, or planning a refactor PR.
---

# solid-refactor

## Overview

How structural change is done here: incrementally, test-pinned, one concern per PR.
It is the method that drained the `Ui` god-class; apply it to the next hot spot.

## The principles, as this repo expresses them

- **SRP — extract cohesive collaborators.** The `Ui` god-class was drained by pulling
  self-contained machinery into its own unit + tests (ToastCenter, Undo,
  Clipboard, SampleBrowser, Record/ExportSession, CardSlots). Smell to hunt: a file
  with dozens of fields spanning unrelated jobs. Model to copy: `gfx/pages/` (a
  file per page, plain functions, what they share in `Page.h`).
- **OCP — tables and controllers over parallel switches.** Behaviour that forced
  lockstep edits across several big `switch`es is now **data**: `ParamDef`/`PageDef`
  (`app/Params.h`), the binding descriptor table (`app/Binding.h` + `Bindings.cpp`),
  and one polymorphic `ModeController` per mode. Adding a mode = one controller + one
  row of `FOLLY_MODES` (`app/PanelState.h`), not edits in four switches.
- **ISP — role interfaces.** The fat `Services` interface was split into
  `Clock`/`Random`/`SamplePreview`/`Recorder`/`Exporter`/`CardStore`/`EngineStatus`/
  `EngineControl` (`app/roles/`). A collaborator depends only on the roles it uses; a
  test stubs only what it touches.
- **DIP — board behind abstractions.** The app core talks to interfaces, so host tests
  and the WASM build substitute in-memory implementations. Keep it that way: no board
  type reaches into app logic.
- **DRY — one source of truth.** Min/max/labels live in the param tables; the binding
  layer reads them (don't re-encode a clamp by hand). Param knowledge is generated into
  JS, not duplicated.

## The method: strangler, pinned by goldens

Change structure **without changing behaviour**, provably:

1. **Pin first.** Ensure the golden screen gate (and relevant host tests) cover the
   behaviour you're about to move. If not, add characterization tests *before* touching
   code.
2. **Introduce the seam** behind the existing code — a new interface/table/collaborator
   that the old path still routes through.
3. **Migrate one slice at a time** behind the old `switch`/field: new path live, old arm
   kept, both producing identical output. Golden stays green.
4. **Delete the old arm** once the new slice passes. Repeat.
5. **One concern per PR.** Mechanical extraction ≠ behaviour change ≠ formatting. Keep
   them separate so review and the golden diff stay meaningful.

## Seams worth copying

- **State that owns its transitions** — `PanelState` (no raw lock/held/mode writes); `Panel`
  keeps its collaborators protected and modes reach them by name.
- **A read-only snapshot across a boundary** — `app/UiFrameState.h`: filled once per frame,
  render reads only it and a `const Ui&` (callers `settle()` first).
- **RAII for cross-context invariants** — `AudioHold` (`app/roles/EngineControl.h`): every
  audio hold is a nesting-safe scope, never a bare lock/unlock pair.
- **One home per fact** — value limits in `app::lim` (`app/Model.h`); the web state layout in
  `WebState.def`, generated into `web-state.js`.
- **One row per page, one switch per landing** — `FOLLY_MODES` (`app/PanelState.h`) and
  `Sequencer::landOne`.
- **Behaviour tests over stubs** — mode controllers are asserted over `StubPanel`, all modes.

To change what a structure is keyed by, add the new key as an identity indirection first (every golden unchanged), and let
the meaning change once, in a PR of its own.

## Anti-patterns (don't)

- A "big bang" rewrite of a hot spot in one PR.
- Moving pixels while claiming a pure refactor — if goldens change, it isn't one.
- Re-encoding facts that a table already owns.
- Widening a public surface to make a refactor observable; prefer per-mode view-state.
- A count baked into a contract, loop or file section instead of `core/Capacity.h`.
- A special case in a registry consumer (`if (id == kDrum)`) instead of a descriptor field.

## Feedback loop

1. Pin the behaviour (goldens/tests green on `main`).
2. Add the seam; migrate one slice behind the old path.
3. Run the quick gate — identical output? If not, the slice changed behaviour; split it.
4. Delete the old arm; repeat until the smell is gone. Each slice is shippable.
