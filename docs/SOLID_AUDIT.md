# Nemesis — SOLID & Code-Health Audit

Scope: firmware C++ (`firmware/src`, ~28k LOC) and the web shell (`web/www`, ~3k LOC JS).
Goal: clean, DRY, elegant, operable, iterable code. This is an audit + a phased remediation
plan, not a set of edits.

Bottom line: the **architecture is good**; the **main application controller is not**. The
codebase already demonstrates most of the patterns it needs — it just doesn't apply them
consistently to one hot spot (`app/Ui`). The single highest-leverage move is to decompose the
`Ui` god class the same way `gfx/Screen.cpp` is already decomposed.

---

## 1. What is already strong (keep and emulate)

These are genuine strengths; the remediation plan builds on them rather than replacing them.

- **Data-driven parameters.** `ParamDef`/`PageDef` tables (`app/Params.h:61`) are a single
  source of truth for ranges, labels, units, and defaults. This is the OCP-friendly pattern we
  want to extend, not undo.
- **DRY across the language boundary.** `web/www/preset-schema.js` is *generated* from the
  firmware tables and **verified in CI-less check** (`tools/check_all.sh` fails if it drifts).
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

### 2.1 SRP — the `Ui` god class  **(severity: high — the headline issue)**

`app/Ui` (`Ui.h:63`, `Ui.cpp` 2693 lines) owns nearly everything the panel does at once:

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

### 2.2 OCP — mode behaviour is smeared across parallel switches  **(severity: high)**

Adding or changing a mode currently requires edits in lockstep across **six** large methods plus
two enums:

- `baseBindings()` — `Ui.cpp:204` (switch on `mode_`)
- `describe()` — `Ui.cpp:275` (350-line switch on binding `B`)
- `apply()` — `Ui.cpp:709` (275-line switch on binding `B`)
- `pressKey()` — `Ui.cpp:1295` (switch on `Key`, with `if (mode_ == …)` arms throughout)
- `knobPlace()` — `Ui.cpp:632`
- `setMode()`/`goBack()` bookkeeping
- the `Mode` enum (`Ui.h:18`) **and** the ~90-value `B` binding enum (`Ui.h:198`)

Nothing is closed for modification; everything is open. Contrast `Screen.cpp`, where a new mode
is one new `drawX()` + one dispatch line.

### 2.3 ISP — `Services` is a fat interface  **(severity: medium)**

`Services` (`app/Services.h:51`) bundles ~40 virtuals spanning unrelated roles: clock/RNG,
sample audition, line-in recording, song export, SD-card slots, and live engine status. Every
implementer (board, host tests, web) must know the whole surface, and a change to, say, the
export contract touches an interface that recording and card code also depend on. The no-op
defaults soften this but also hide which capabilities a given client actually needs.

Natural seams: `Clock`/`Random`, `SamplePreview`, `Recorder`, `Exporter`, `CardStore`,
`EngineStatus`.

### 2.4 DRY — repetition inside `Ui`  **(severity: medium)**

- The clamp-edit idiom `x = (T)clampi(x + d, lo, hi)` is hand-written in **dozens** of `apply()`
  cases (`Ui.cpp:716-791…`). The min/max already live in the param tables; the binding layer
  re-encodes them by hand.
- Mode-view cycling + its toast string table is copy-pasted for STEP / MIXER / PROJECT / SONG
  (`Ui.cpp:1322-1350`): same `(sub_+1)%n` + `static const char* kViews[]` shape four times.
- The `B` enum (~90 values, `Ui.h:198`) is a second, parallel description of parameters that the
  `ParamDef` tables already describe — the thing the project went out of its way to generate for
  JS is re-hand-rolled here for the panel.

### 2.5 DIP/coupling — the view depends on the whole god object  **(severity: low)**

`Screen.cpp`'s `drawX()` functions take a concrete `Ui&` and read ~70 public getters
(`Ui.h:85-194`). That large public surface is both a symptom of 2.1 and an obstacle to changing
`Ui` internals. Once modes are objects, the view can depend on per-mode view-state instead of
the whole controller.

### 2.6 Web shell — a smaller, separate god object  **(severity: low)**

`web/www/app.js` keeps one global mutable `S` (`app.js:11`) and mixes worker lifecycle, audio
graph, export/download, note-pattern generation, and DOM wiring in ~400 lines. Fine at today's
size, but it's the same shape as `Ui` in miniature and will resist growth.

### LSP
No material violations found. The `Services` optional-capability defaults are a reasonable
pattern (though they overlap with the ISP finding).

---

## 3. Operability & iterability gaps

- **No CI.** `check_all.sh` is explicitly "everything that is checked … on this computer (there
  is no CI)". The whole safety net depends on one person remembering to run it on one machine.
  This is the biggest *iterability* risk, and it gates how aggressively the refactors below can
  proceed.
- **Golden outputs exist but aren't a gate for all modes.** `render_screens`/`render_boot` and
  the boot-image reference give us characterization tests almost for free — worth promoting to a
  per-mode screenshot gate before refactoring `Ui`.
- **Large public surface on `Ui`** (~70 getters) makes internal change observable to the view
  and the tests, raising the cost of each refactor until modes are split.

---

## 4. Remediation plan (phased, lowest-risk first)

The ordering is deliberate: make change *safe* first, then do the mechanical extractions, then
the structural split, then interfaces. Each step is independently shippable and verifiable with
the existing harness.

### Phase 0 — make iteration safe (do first, ~0.5–1 day)
1. Add CI that runs `tools/check_all.sh --quick` on every push/PR (host tests + preset data +
   schema-drift check). Add the full run nightly or on tag.
2. Promote `render_screens` to a golden-image test covering **all ten modes** and their
   sub-views, committed as reference PGMs like the boot image already is. This pins `Ui`
   behaviour before touching it.

### Phase 1 — extract cohesive collaborators out of `Ui` (mechanical, high safety)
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

### Phase 2 — split modes (the structural fix for 2.1 + 2.2)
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
2. **Replace the `B` enum + `describe`/`apply` switches with a binding descriptor table** (2.4)
   co-located with `ParamDef` — `{label, min/max accessor, apply fn}`. This extends the existing
   table-driven approach to the UI layer, collapses the clamp-edit boilerplate, and removes the
   parallel parameter description.
   **Done (#14):** `app/Binding.h` + `app/Bindings.cpp` hold a descriptor table (`kBindDescs`, 33 rows: label, field reference, min/max
   (or a `hiFn`), flags, bar, optional `show`/`after` hooks). `Ui::describe`/`apply`/`knobPlace` and the tracker's `touch` look a
   field binding up (`B::Table` + `Bind::bd`) instead of switching on it; the clamp-edit is written once (`bindApply`). The `B`
   enum fell from 88 values to 55 (the genuinely bespoke ones + the `Table` marker). Golden images unchanged.

### Phase 4 — web shell (optional, low priority)
Factor `app.js`'s `S` into small modules (engine transport, audio graph, export, pattern player,
DOM) once/if it grows.
**Done:** `app.js` is now a small composition root over `app-engine.js` (worker + ring), `app-audio.js`,
`app-export.js`, `app-player.js`, `app-library.js`, `app-verdicts.js`, `app-panel.js`, `app-lessons.js` and
`app-bench.js`; there is no shared `S` (`window.Nemesis` is the narrow face `learn.js` and `web/test` use).

---

## 5. Priority summary

| # | Finding | Principle | Severity | Effort | Phase |
|---|---------|-----------|----------|--------|-------|
| 1 | `Ui` god class | SRP | High | L | 1–2 |
| 2 | Mode behaviour across 6 switches | OCP | High | M | 2 |
| 3 | No CI / partial golden gates | Operability | High | S | 0 |
| 4 | Fat `Services` interface | ISP | Medium | M | 3 |
| 5 | Clamp-edit + view-cycle + `B`-enum repetition | DRY | Medium | M | 3 |
| 6 | View coupled to whole `Ui` | DIP | Low | — | falls out of 2 |
| 7 | `app.js` `S` god object | SRP | Low | S | 4 |

Do **3 → 1 → 2 → 4/5**. Everything after Phase 0 is incremental and test-pinned, so the codebase
stays shippable at every step.
