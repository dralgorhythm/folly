#ifndef __APP_MODES_MODECONTROLLER_H
#define __APP_MODES_MODECONTROLLER_H

#include <stdint.h>

#include "app/Binding.h"
#include "app/Cell.h"

// One mode's behaviour on the panel; a new mode is a controller and a line in Ui::controller(). It owns only its own
// view state and reaches everything else through the Panel& it is built over (app/Panel.h), never Ui. False from a call
// means "not mine": Ui then goes on to its shared switch, for what more than one mode uses. A knob that only turns a
// number is a field row (Binding.h).
namespace app {

class Panel;
enum class Key : uint8_t;

class ModeController {
   public:
    virtual ~ModeController() {}

    // `out` arrives with every knob B::None: set the ones this mode has now. Ui remaps the sample knobs on top.
    virtual void bindings(Bind out[8]) const = 0;

    // True: `c` is filled; Ui adds the corner tag after.
    virtual bool describe(const Bind& b, int i, Cell& c) const {
        (void)b;
        (void)i;
        (void)c;
        return false;
    }

    // A turn of `d` detents. True: done.
    virtual bool apply(const Bind& b, int d) {
        (void)b;
        (void)d;
        return false;
    }

    // Where a knob's value sits between its limits (Ui::knobPlace). False also when it has no place now.
    virtual bool place(const Bind& b, int& value, int& lo, int& hi) const {
        (void)b;
        (void)value;
        (void)lo;
        (void)hi;
        return false;
    }

    // clicks: a knob that takes only which way it is turned: a click worth several is that many of them (Ui::stepped).
    // gap: how far apart its values sit on its travel, 0..1 (Ui::knobPlace's `stop`), where its cell has a bar or
    // `place` does not say it.
    virtual bool clicks(const Bind& b) const {
        (void)b;
        return false;
    }
    virtual bool gap(const Bind& b, float& g) const {
        (void)b;
        (void)g;
        return false;
    }

    // The value bar 0..1 without building the cell. It must return what describe() puts on c.bar. < 0: no bar, or not
    // this controller's knob.
    virtual float bar(const Bind& b) const {
        (void)b;
        return -1.0f;
    }
    // Where on that bar a moved knob sounds now, 0..1. < 0: nothing moves it.
    virtual float live(const Bind& b) const {
        (void)b;
        return -1.0f;
    }

    // Asked before Ui's own handling. True: done. False: Ui does what the key does everywhere.
    virtual bool key(Key k) {
        (void)k;
        return false;
    }

    // The number of the project this knob turns (Ui::knobOf: CLEAR, a controller, a mover). Null: none. A MODEL or a
    // setup value app/SongMoves.h's knobAt names.
    virtual const void* value(const Bind& b) const {
        (void)b;
        return nullptr;
    }

    // All turns of the knobs with the same number are one step of UNDO, however long between them. 0: not so.
    virtual uint32_t visit(const Bind& b) const {
        (void)b;
        return 0;
    }
    // Another input is about to act: do now what waits for the hand to rest.
    virtual void rest() {}
};

}   // namespace app

#endif
