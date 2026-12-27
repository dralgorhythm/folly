---
name: solid-refactor
description: How this repo restructures code without changing behaviour. Use when splitting a big class or interface, replacing switches with tables, or planning a refactor PR.
---

# solid-refactor

## The method

Change structure without changing behaviour, provably:

1. **Pin first.** The goldens or a host test cover the behaviour you're about to move. If not, add the test before touching the code.
2. **Add the seam** behind the existing code: an interface, table or collaborator the old path goes through.
3. **Move one slice at a time** and run the quick gate. If the output differs, the slice changed behaviour: split it.
4. **Delete the old arm** once its slice passes. Every slice can ship.
5. **One concern per pull request.** Moving code, changing behaviour and formatting are apart. If a golden changes, it isn't a refactor.

To change what a structure is keyed by, add the new key beside the old one first (every golden unchanged), and let the meaning change once, in a pull request of its own.

## Shapes to copy

- **A file per job.** `app/Undo.h`, `app/Clipboard.h`, `app/Toasts.h`, `app/ExportSession.h` came out of `Ui`, each with its tests; `gfx/pages/` is a file a page. Look for a file with dozens of fields that serve unrelated jobs.
- **Tables over parallel switches.** `ParamDef` and `PageDef`, the bindings (`app/Binding.h`, `Bindings.cpp`), and one `ModeController` a mode: a new page is a controller and a row of `FOLLY_MODES` (`app/PanelState.h`).
- **Small roles** (`app/roles/`): a collaborator takes only the roles it uses, and a test stubs only those. No board type reaches into app logic.
- **One home per fact:** value limits in `app::lim` (`app/Model.h`), read by the bindings; the web's state layout in `web/src/WebState.def`, which makes `web-state.js`.
- **State that owns its transitions:** `PanelState` has no raw writes of lock, held key or mode.
- **A read-only copy across a boundary:** `app/UiFrameState.h` is filled once a frame, and a page reads only it and a `const Ui&`.
- **A scope for a cross-context invariant:** every audio hold is an `AudioHold` (`app/roles/EngineControl.h`), never a bare lock and unlock.
- **Behaviour tests over stubs:** `StubPanel` in `tests/app/test_panel_modes.cpp`, over all modes.

## Don't

- Rewrite a hot spot in one pull request.
- Write down again what a table already owns.
- Widen a public surface to make a refactor observable.
- Bake a count into a contract, loop or file section: it belongs in `core/Capacity.h`.
- Special-case in a registry's consumer (`if (id == kDrum)`): add a field to the descriptor.
