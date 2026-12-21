---
name: solid-refactor
description: Nemesis's signature decomposition method — SOLID applied the way this repo does it. Use when breaking up a god-object, replacing parallel switches with tables/controllers, splitting a fat interface, or planning a test-pinned refactor PR.
---

# solid-refactor

## Overview

How structural change is done here: incrementally, test-pinned, one concern per PR.
The governing record is `docs/SOLID_AUDIT.md` (the audit, the phases, what's done).
This skill is the reusable method behind that campaign — apply it to the next hot spot,
not just `Ui`.

## The principles, as this repo expresses them

- **SRP — extract cohesive collaborators.** The `Ui` god-class was drained by pulling
  self-contained machinery into its own unit + tests (ToastCenter, UndoStack,
  Clipboard, SampleBrowser, Record/ExportSession, CardSlots). Smell to hunt: a file
  with dozens of fields spanning unrelated jobs. Model to copy: `gfx/PrismFace.cpp` (a
  file per page, plain functions; `gfx/Screen.cpp` is the file to shrink).
- **OCP — tables and controllers over parallel switches.** Behaviour that forced
  lockstep edits across several big `switch`es is now **data**: `ParamDef`/`PageDef`
  (`app/Params.h`), the binding descriptor table (`app/Binding.h` + `Bindings.cpp`),
  and one polymorphic `ModeController` per mode. Adding a mode = one controller + one
  line in `Ui::controller()`, not edits in four switches.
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
   code. (This is why Phase 0 added the per-mode golden gate.)
2. **Introduce the seam** behind the existing code — a new interface/table/collaborator
   that the old path still routes through.
3. **Migrate one slice at a time** behind the old `switch`/field: new path live, old arm
   kept, both producing identical output. Golden stays green.
4. **Delete the old arm** once the new slice passes. Repeat.
5. **One concern per PR.** Mechanical extraction ≠ behaviour change ≠ formatting. Keep
   them separate so review and the golden diff stay meaningful.

## Where the campaign is now (check `docs/SOLID_AUDIT.md` for truth)

The `Ui` campaign is done, tail and audit round 3 included. Seams worth copying when you
apply the method elsewhere:

- **State that owns its transitions** — `PanelState` (no raw lock/held/mode writes); `Panel`
  keeps its collaborators protected and modes reach them by name.
- **A read-only snapshot across a boundary** — `app/UiFrameState.h`: filled once per frame,
  render reads only it and a `const Ui&` (callers `settle()` first).
- **RAII for cross-context invariants** — `AudioHold` (`app/roles/EngineControl.h`): every
  audio hold is a nesting-safe scope, never a bare lock/unlock pair.
- **One home per fact** — value limits in `app::lim` (`app/Model.h`); the web state layout in
  `WebState.def`, generated into `web-state.js`.
- **Behaviour tests over stubs** — mode controllers are asserted over `StubPanel`, all modes.

New structural work comes from the open issues.

## Re-keying without changing behaviour (the redesign's phase A)

To change what a structure is keyed by (part → sound, `page*8+param` → `ParamId`) without a
cutover in the same PR:

1. Add the new key as an **identity indirection**: a capacity constant equal to today's count
   (`kSounds = 7`) and a map that returns today's value (`lane -> sound = Lane.part`).
2. Keep a **shim at the old call sites** (`lockKey(page, param)` returns the registry's key),
   so files owned by other streams don't change.
3. Every golden (screen, LCD stream, audio render) stays identical. If one moves, the slice
   changed behaviour: split it.
4. The real change (counts, meaning) happens once, at the planned cutover, with every changed
   golden listed in the change manifest.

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
