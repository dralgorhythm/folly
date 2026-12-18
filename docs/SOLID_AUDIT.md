# Nemesis — SOLID & Code-Health Audit

Scope: firmware C++ (`firmware/src`, ~30k LOC) and the web shell (`web/www`, ~3k LOC JS).
Goal: clean, DRY, elegant, operable, iterable code. This began as an audit + a phased
remediation plan; Phases 0–4 have since been delivered, so it now doubles as the record of
why the architecture is shaped this way and what the completed campaign changed.

> **Status (2026-12-18): the campaign is done.** CI and the per-mode golden gate
> are in (#16, #17); the cohesive collaborators are extracted out of `Ui` (#4–#9 →
> ToastCenter, UndoStack, Clipboard, SampleBrowser, Record/ExportSession, CardSlots); every
> mode is a `ModeController` and the parallel mode switches are gone (#10–#12); `Services` is
> split into role interfaces (#13); the binding descriptor table replaced the `B`-enum
> switches (#14); the web shell's `S` god object is factored into modules (#15). `Ui.cpp` fell
> from ~2,700 lines to ~1,300. The tail is closed too: `PanelState` + `Panel` own the shared
> panel/lock/hold state and the `friend`+`Ui&` is gone (#33 → #44); disabled knobs say why via
> `Cell::disabledMsg` (#34 → #48); one knob step/clamp (#37 → #46) and one `modeHoldsLock`
> predicate (#36 → #45); per-mode opaque binding tags (#38 → #52); glyphs in `Fmt.h` (#40 → #51).
> Audit round 3 (#55; issues #56–#64) then made the boundaries hold: every audio hold is a
> nesting-safe RAII `AudioHold` (#87), one home for value limits `app::lim` (#88), the web
> state layout generated from `WebState.def` (#91), render reads a `const Ui&` (#92),
> `PanelState` owns its transitions (#93), `Panel`'s collaborators are protected (#99), and the
> frame draws from one `UiFrameState` snapshot (#100). Each finding below is annotated with
> how it was resolved.

Bottom line (original): the **architecture was good**; the **main application controller was
not**. The codebase already demonstrated most of the patterns it needed — it just didn't apply
them consistently to one hot spot (`app/Ui`). The highest-leverage move was to decompose the
`Ui` god class the same way `gfx/Screen.cpp` already was. **That decomposition is now done.**

---

## 1. What is already strong (keep and emulate)

These are genuine strengths; the remediation plan builds on them rather than replacing them.

- **Data-driven parameters.** `ParamDef`/`PageDef` tables (`app/Params.h:61`) are a single
  source of truth for ranges, labels, units, and defaults. This is the OCP-friendly pattern we
  want to extend, not undo.
- **DRY across the language boundary.** `web/www/preset-schema.js` is *generated* from the
  firmware tables and **verified by the checks** (`tools/check_all.sh` — now also CI's quick run
  — fails if it drifts).
  No hand-maintained duplicate of param knowledge in JS.
- **DRY across targets.** The web build (`web/CMakeLists.txt`) compiles the *same* C++ engine,
  app core, sampler and effects to WASM. The browser isn't a reimplementation — it's the
  firmware minus the board.
- **Dependency inversion where it counts.** `app::Services` (`app/Services.h:51`) and
  `PresetStorage` (`app/Params.h:149`) abstract the board away from the app core, so the host
  tests and the web build substitute in-memory implementations. This is proper DIP.
- **Clean data model.** `Project` and its sub-structs (`app/Model.h:154`) are POD, memcpy-able,
  with documented, versioned file migration. Save/undo/copy are trivial and total.
- **A per-mode view that is already decomposed.** `gfx/Screen.cpp` has exactly one `drawX()`
  free function per mode and a single dispatch `switch` (`Screen.cpp:1555`). This is the model
  the controller should copy.
- **Strong test harness.** Host suites for app/audio/storage/midi/cost, a **null test**
  comparing the WASM render against the native render, a boot-image reference, and preset
  round-trip checks (`tools/check_all.sh`). Refactors can be done safely because behaviour is
  pinned.

---

## 2. SOLID findings

### 2.1 SRP — the `Ui` god class  **(severity: high — the headline issue)**  ·  **RESOLVED**

> **Resolved (Phases 1–2).** The collaborators below were each extracted into their own unit +
> tests (#4–#9), and the ten modes became `ModeController` objects (#10–#12). `Ui.cpp` is now
> ~1,300 lines (was ~2,700) and `Ui` is the thin shell described in Phase 2. The original
> finding, as it stood:

At the time of the audit, `app/Ui` (`Ui.h:63`, `Ui.cpp` ~2,700 lines) owned nearly everything
the panel did at once:

- 10 modes (`Mode::Play … Record`), their bindings, cells, and key handling;
- the sample browser (folder/sample "pick" machinery, `pickFor`/`pickTurn`/`pickFolderTurn`, ~15 methods + `laneFolder_`/`stepFolder_`/`catLast_` state);
- recording (`recKey`/`recLeave`/`recKeepTake` + `RecSettings`/`RecStatus`/`recLevel_`);
- export (`exportSong`, `export_`, `exportNote_`);
- a one-level undo engine (`U` enum of 15 kinds, `Undo` struct, `remember`/`undo`, plus `undoLane_`/`undoPattern_`/`undoSong_`/`undoFxAll_`/`undoProject_`…);
- clipboards for lane/pattern/song;
- slice editing and AUTO-loop fitting;
- the tracker sub-view;
- the cost-model `Ladder` cache;
- card-slot caching and toasts/LED flashes.

Evidence of the smell: **~100 member fields** (`Ui.h:302-401`) and ~90 methods. Changing any one
feature means navigating a 2.7k-line file where that feature is interleaved with nine others.

### 2.2 OCP — mode behaviour is smeared across parallel switches  **(severity: high)**  ·  **RESOLVED**

> **Resolved (Phase 2 + Phase 3.2).** The parallel switches are gone: each mode is a
> `ModeController` (one `bindings`/`describe`/`apply`/`key` per mode, dispatched from
> `Ui::controller()`, mirroring `Screen.cpp`'s one `drawX()` per mode), and the `describe`/
> `apply` switches on the `B` enum were replaced by the binding descriptor table (#14, see
> Phase 3.2). Adding a mode is now one controller + one line, not six edits. The original
> finding, as it stood:

At the time of the audit, adding or changing a mode required edits in lockstep across **six**
large methods plus two enums:

- `baseBindings()` — `Ui.cpp:204` (switch on `mode_`)
- `describe()` — `Ui.cpp:275` (350-line switch on binding `B`)
- `apply()` — `Ui.cpp:709` (275-line switch on binding `B`)
- `pressKey()` — `Ui.cpp:1295` (switch on `Key`, with `if (mode_ == …)` arms throughout)
- `knobPlace()` — `Ui.cpp:632`
- `setMode()`/`goBack()` bookkeeping
- the `Mode` enum (`Ui.h:18`) **and** the ~90-value `B` binding enum (`Ui.h:198`)

Nothing is closed for modification; everything is open. Contrast `Screen.cpp`, where a new mode
is one new `drawX()` + one dispatch line.

### 2.3 ISP — `Services` is a fat interface  **(severity: medium)**  ·  **RESOLVED**

> **Resolved (Phase 3.1, #13).** `Services` is split into the role interfaces named below —
> `Clock`, `Random`, `SamplePreview`, `Recorder`, `Exporter`, `CardStore`, `EngineStatus`,
> `EngineControl` (`app/roles/`). The board composes them; each collaborator and host test
> depends only on the roles it uses. The original finding, as it stood:

At the time of the audit, `Services` (`app/Services.h:51`) bundled ~40 virtuals spanning
unrelated roles: clock/RNG,
sample audition, line-in recording, song export, SD-card slots, and live engine status. Every
implementer (board, host tests, web) must know the whole surface, and a change to, say, the
export contract touches an interface that recording and card code also depend on. The no-op
defaults soften this but also hide which capabilities a given client actually needs.

Natural seams: `Clock`/`Random`, `SamplePreview`, `Recorder`, `Exporter`, `CardStore`,
`EngineStatus`.

### 2.4 DRY — repetition inside `Ui`  **(severity: medium)**  ·  **RESOLVED**

> **Resolved (#14, #45, #46, #52, #88).** The clamp-edit idiom is written once (`bindApply`), the
> knob step/clamp arithmetic has one home (#46), the lock-bearing-mode predicate is one
> `modeHoldsLock` (#45), the `B` enum became per-mode opaque tags (#52), and value limits live
> in `app::lim` (#88). The original finding, as it stood:

- The clamp-edit idiom `x = (T)clampi(x + d, lo, hi)` is hand-written in **dozens** of `apply()`
  cases (`Ui.cpp:716-791…`). The min/max already live in the param tables; the binding layer
  re-encodes them by hand.
- Mode-view cycling + its toast string table is copy-pasted for STEP / MIXER / PROJECT / SONG
  (`Ui.cpp:1322-1350`): same `(sub_+1)%n` + `static const char* kViews[]` shape four times.
- The `B` enum (~90 values, `Ui.h:198`) is a second, parallel description of parameters that the
  `ParamDef` tables already describe — the thing the project went out of its way to generate for
  JS is re-hand-rolled here for the panel.

### 2.5 DIP/coupling — the view depends on the whole god object  **(severity: low)**  ·  **RESOLVED**

> **Resolved (#44, #92, #93, #99, #100).** Controllers reach shared state through `PanelState`
> (which owns its transitions) and `Panel`'s named accessors, not `friend`+`Ui&`; render takes a
> `const Ui&` and reads the interrupt side only through the `UiFrameState` snapshot. Growing
> `UiFrameState` per viewport concept is the `viewport-redesign` skill's job. The original
> finding, as it stood:
(`Ui.h:85-194`). That large public surface is both a symptom of 2.1 and an obstacle to changing
`Ui` internals. Once modes are objects, the view can depend on per-mode view-state instead of
the whole controller.

### 2.6 Web shell — a smaller, separate god object  **(severity: low)**  ·  **RESOLVED**

> **Resolved (Phase 4, #15).** `app.js` is now a small composition root over focused ES modules
> (`app-engine`, `app-audio`, `app-export`, `app-player`, `app-library`, `app-verdicts`,
> `app-panel`, `app-lessons`, `app-bench`); there is no shared `S`. The original finding, as it
> stood:

At the time of the audit, `web/www/app.js` kept one global mutable `S` (`app.js:11`) and mixed
worker lifecycle, audio
graph, export/download, note-pattern generation, and DOM wiring in ~400 lines. Fine at today's
size, but it's the same shape as `Ui` in miniature and will resist growth.

### LSP
No material violations found. The `Services` optional-capability defaults are a reasonable
pattern (though they overlap with the ISP finding).

---

## 3. Operability & iterability gaps  ·  **RESOLVED (Phase 0)**

- **No CI → CI.** *(Resolved, #16.)* `.github/workflows/ci.yml` now runs `check_all.sh --quick`
  (host tests + preset data + schema-drift check) on every push/PR to `main`; since #89/#102 it
  also builds the ARM firmware and the WASM engine and runs the web tests in headless Chrome.
  Only the DSP fork check (private `ref/upstream`) stays local. The safety net no longer depends on one person remembering.
- **Golden outputs promoted to a per-mode gate.** *(Resolved, #17.)* `test_screens_golden`
  checks every screen state of `ScreenStates.h` against committed `tests/app/golden/*.pgm`
  (`DBOY_UPDATE_GOLDEN=1` rewrites them for a deliberate pixel change). This pinned `Ui`
  behaviour before and throughout the Phase 1–2 refactors.
- **Large public surface on `Ui`** (~70 getters) — *addressed; see 2.5 (#44, #92, #100).*

---

## 4. Remediation plan (phased, lowest-risk first)

The ordering is deliberate: make change *safe* first, then do the mechanical extractions, then
the structural split, then interfaces. Each step is independently shippable and verifiable with
the existing harness.

### Phase 0 — make iteration safe (do first, ~0.5–1 day)  ·  **DONE (#16, #17)**
1. Add CI that runs `tools/check_all.sh --quick` on every push/PR (host tests + preset data +
   schema-drift check). Add the full run nightly or on tag.
2. Promote `render_screens` to a golden-image test covering **all ten modes** and their
   sub-views, committed as reference PGMs like the boot image already is. This pins `Ui`
   behaviour before touching it.

### Phase 1 — extract cohesive collaborators out of `Ui` (mechanical, high safety)  ·  **DONE (#4–#9)**
Pull self-contained machinery into its own unit + tests, one per PR, in this order (least
entangled first):
1. `ToastCenter` + LED-flash state (`toast_`, `flashLane_`, …).
2. `UndoStack` (the `U` enum, `Undo` struct, `remember`/`undo`, all `undo*_` buffers).
3. `Clipboard` (lane/pattern/song clip state + copy/paste).
4. `SampleBrowser` (the whole pick/folder subsystem + `laneFolder_`/`stepFolder_`/`catLast_`).
5. `RecordSession` and `ExportSession`.
6. `CardSlots` (the `slots_`/`slotHas_`/`cardRead_` cache + `refreshCard`/`slotInfo`).

Each extraction shrinks `Ui` and adds focused tests. None changes behaviour → the Phase 0 golden
tests stay green throughout.

### Phase 2 — split modes (the structural fix for 2.1 + 2.2)  ·  **DONE (#10–#12); boundary tightened (#44, #93, #99)**
Introduce a `ModeController` interface mirroring `Screen.cpp`'s per-mode shape:
```
struct ModeController {
  virtual void bindings(Bind out[8]) const = 0;
  virtual void describe(const Bind&, int i, Cell&) = 0;
  virtual void apply(const Bind&, int d) = 0;
  virtual bool key(Key) = 0;      // false → fall through to global handling
  virtual void cycleView() {}
};
```
One class per mode (`PlayMode`, `StepMode`, …), each holding only its own view-state. `Ui`
becomes a thin shell: shared `Project`/`Transport` + the active controller + the global
key/transport handling. **Migrate one mode at a time behind the existing `switch`** (strangler
pattern): keep the old arm until the new controller passes the golden test for that mode, then
delete the arm. This removes the parallel switches of 2.2 incrementally.

### Phase 3 — tighten interfaces (after the split makes dependencies visible)
1. **Split `Services`** (2.3) into role interfaces; each mode controller depends only on the
   ones it uses (`BrowseMode`→`SamplePreview`, `RecordMode`→`Recorder`, etc.). The board composes
   them; host tests stub only what a test touches.
   **Done (#13):** `app/roles/` holds `Clock`, `Random`, `SamplePreview`, `Recorder`, `Exporter`,
   `CardStore`, `EngineStatus`, `EngineControl`; the board composes them and host/web substitute
   only what they touch.
2. **Replace the `B` enum + `describe`/`apply` switches with a binding descriptor table** (2.4)
   co-located with `ParamDef` — `{label, min/max accessor, apply fn}`. This extends the existing
   table-driven approach to the UI layer, collapses the clamp-edit boilerplate, and removes the
   parallel parameter description.
   **Done (#14):** `app/Binding.h` + `app/Bindings.cpp` hold a descriptor table (`kBindDescs`, 33 rows: label, field reference, min/max
   (or a `hiFn`), flags, bar, optional `show`/`after` hooks). `Ui::describe`/`apply`/`knobPlace` and the tracker's `touch` look a
   field binding up (`B::Table` + `Bind::bd`) instead of switching on it; the clamp-edit is written once (`bindApply`). The `B`
   enum fell from 88 values to 55 (the genuinely bespoke ones + the `Table` marker). Golden images unchanged.
   **Then (#38):** the 55 no longer share one header. `B` keeps the 8 tags read beyond their owner (`None`, `Table`, the `Root`/`Folder`/
   `Length`/`Hits` Ui draws for several modes, and `StepSample`/`Param` for the SHIFT remap); every other tag is an `enum Tag` inside its
   mode, starting at `B::Mode`, and `Bind::id` is an opaque `int16_t`. Golden images unchanged.

### Phase 4 — web shell (optional, low priority)
Factor `app.js`'s `S` into small modules (engine transport, audio graph, export, pattern player,
DOM) once/if it grows.
**Done:** `app.js` is now a small composition root over `app-engine.js` (worker + ring), `app-audio.js`,
`app-export.js`, `app-player.js`, `app-library.js`, `app-verdicts.js`, `app-panel.js`, `app-lessons.js` and
`app-bench.js`; there is no shared `S` (`window.Nemesis` is the narrow face `learn.js` and `web/test` use).

---

## 5. Priority summary

| # | Finding | Principle | Severity | Phase | Status |
|---|---------|-----------|----------|-------|--------|
| 1 | `Ui` god class | SRP | High | 1–2 | ✅ done (#4–#12) |
| 2 | Mode behaviour across 6 switches | OCP | High | 2 | ✅ done (#10–#12, #14) |
| 3 | No CI / partial golden gates | Operability | High | 0 | ✅ done (#16, #17) |
| 4 | Fat `Services` interface | ISP | Medium | 3 | ✅ done (#13) |
| 5 | Clamp-edit + view-cycle + `B`-enum repetition | DRY | Medium | 3 | ✅ done (#14, #45, #46, #52, #88) |
| 6 | View coupled to whole `Ui` | DIP | Low | falls out of 2 | ✅ done (#44, #92, #93, #99, #100) |
| 7 | `app.js` `S` god object | SRP | Low | 4 | ✅ done (#15) |

The plan was executed **3 → 1 → 2 → 4/5**, each step incremental and test-pinned, so the codebase
stayed shippable throughout. Nothing from this audit is open; the next structural work is
whatever the open issues name. See the `solid-refactor` skill for the method.
