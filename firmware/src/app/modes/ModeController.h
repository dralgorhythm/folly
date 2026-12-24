#ifndef __APP_MODES_MODECONTROLLER_H
#define __APP_MODES_MODECONTROLLER_H

#include <stdint.h>

#include "app/Binding.h"
#include "app/Cell.h"

// One mode's behaviour on the panel: what its eight knobs are, what a cell shows, what a turn does, what its keys do. It is the controller's half of
// what gfx/Screen.cpp already does for the view (one file per page in gfx/pages, dispatched from drawScreen): a new mode is one new controller and one line in
// Ui::controller(), not an edit in four parallel switches.
//
// A controller owns only its own view-state (the SONG row, PROJECT's sub-view...) and reaches the project, the transport and the panel's shared state
// through the Panel& it is built over (app/Panel.h) — the shared PanelState, the collaborators and the roles — not a friend Ui& into Ui's internals (issue
// #33). Ui is the shell: the active mode, the mode controllers, and the whole-panel operations a controller asks for (setMode, goBack, loadSlot, ...).
//
// Every mode has a controller. The calls that several modes share return false for "not mine": Ui then goes on to its own shared switch, which holds what
// more than one mode uses (ROOT, FOLDER, LENGTH and HITS: ROOT and LENGTH are on PLAY and on STEP). A knob that only turns a number is a field row (Binding.h), whichever modes show it.
namespace app {

class Panel;
enum class Key : uint8_t;

class ModeController {
   public:
    virtual ~ModeController() {}

    // The eight knobs. `out` arrives with every knob B::None: set the ones this mode (and its current view) has. Ui applies the knob key remap of the sample
    // knobs on top of what comes back.
    virtual void bindings(Bind out[8]) const = 0;

    // What a cell shows for a knob of this mode. True: `c` is filled (Ui adds the corner tag after). False: not this controller's knob, Ui's shared switch has it.
    virtual bool describe(const Bind& b, int i, Cell& c) const { (void)b; (void)i; (void)c; return false; }

    // A turn of `d` detents on a knob of this mode. True: done. False: Ui's shared switch has it.
    virtual bool apply(const Bind& b, int d) { (void)b; (void)d; return false; }

    // Where a knob's value sits between its limits (for a panel whose knobs have stops: Ui::knobPlace). True: `value`, `lo`, `hi` say it. False: not this
    // controller's knob, or it has no place now (below 0 in Ui's switch).
    virtual bool place(const Bind& b, int& value, int& lo, int& hi) const { (void)b; (void)value; (void)lo; (void)hi; return false; }

    // How far apart a knob's values sit on its travel, 0..1 (Ui::knobPlace's `stop`), for a knob whose cell has a bar, or whose `place` does not say it (an
    // octave is twelve of the 48). True: `g` says it. False: not this controller's knob, Ui's shared switch has it (none: 0).
    // A knob of this mode's own that takes only which way it is turned: a click worth several is that many of them (Ui::stepped, which answers for the
    // shared knobs and the sound pages itself).
    virtual bool clicks(const Bind& b) const { (void)b; return false; }
    virtual bool gap(const Bind& b, float& g) const { (void)b; (void)g; return false; }

    // The knob's value bar 0..1 for Ui::knobPlace, without building the cell (hit on every web knob-drag), for this mode's bespoke knobs whose cell carries
    // one. It must return the same value describe() puts on c.bar. < 0: no bar, or not this controller's knob (Ui's own switch, or the place() path, has it).
    virtual float bar(const Bind& b) const { (void)b; return -1.0f; }
    // Where on that bar a knob that a mover moves sounds now, 0..1. < 0: nothing moves it.
    virtual float live(const Bind& b) const { (void)b; return -1.0f; }

    // A key pressed while this mode is on screen, before Ui's own handling. True: done. False: falls through to Ui (the keys that do the same everywhere,
    // and this mode's keys where it has nothing of its own to do).
    virtual bool key(Key k) { (void)k; return false; }

    // The number of the project this knob turns, for what names a knob by its number (Ui::knobOf: CLEAR, a controller, a mover). Null: not this controller's
    // knob, or it does something else than turn one number. What cannot be named there (a MODEL, a setup value) app/SongMoves.h's knobAt says.
    virtual const void* value(const Bind& b) const { (void)b; return nullptr; }

    // A knob that is part of a longer choice: all its turns, and those of every other knob with the same number, are one step of UNDO, however long
    // between them. 0: it is not.
    virtual uint32_t visit(const Bind& b) const { (void)b; return 0; }
    // Another input is about to act: what waits for the hand to rest happens now.
    virtual void rest() {}
    // (no cycleView: a key opens one page and again goes home, design 11; a page's faces are the arrows', Ui::stepFace)
};

}  // namespace app

#endif
