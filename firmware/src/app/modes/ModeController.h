#ifndef __APP_MODES_MODECONTROLLER_H
#define __APP_MODES_MODECONTROLLER_H

#include <stdint.h>

#include "app/Binding.h"
#include "app/Cell.h"

// One mode's behaviour on the panel; a new one is a controller and a row in FOLLY_MODES (app/PanelState.h). It reaches
// everything through Panel (app/Panel.h), never Ui. False from a call means "not mine": Ui's shared switch goes on. A
// knob that only turns a number is a field row (Binding.h).
namespace app {

class Panel;
enum class Key : uint8_t;

class ModeController {
   public:
    virtual ~ModeController() {}

    // Every knob arrives as B::None: set those this mode has now.
    virtual void bindings(Bind out[8]) const = 0;

    // True: `c` is filled; Ui adds the corner tag.
    virtual bool describe(const Bind& b, int i, Cell& c) const {
        (void)b;
        (void)i;
        (void)c;
        return false;
    }

    // `d` detents. True: done.
    virtual bool apply(const Bind& b, int d) {
        (void)b;
        (void)d;
        return false;
    }

    // Its value and limits (Ui::knobPlace). False also when it has no place now.
    virtual bool place(const Bind& b, int& value, int& lo, int& hi) const {
        (void)b;
        (void)value;
        (void)lo;
        (void)hi;
        return false;
    }

    // clicks: the knob only takes a direction, so a click worth several is sent that many times (Ui::stepped). gap: how
    // far apart its values sit on its travel, 0..1 (Ui::knobPlace's `stop`), for a cell with a bar or where `place`
    // does not say it.
    virtual bool clicks(const Bind& b) const {
        (void)b;
        return false;
    }
    virtual bool gap(const Bind& b, float& g) const {
        (void)b;
        (void)g;
        return false;
    }

    // The value bar 0..1 without building the cell: must be what describe() puts on c.bar. < 0: no bar, or not this
    // controller's knob.
    virtual float bar(const Bind& b) const {
        (void)b;
        return -1.0f;
    }
    // Where on that bar a moved knob sounds now. < 0: nothing moves it.
    virtual float live(const Bind& b) const {
        (void)b;
        return -1.0f;
    }

    // Asked before Ui's own handling. True: done.
    virtual bool key(Key k) {
        (void)k;
        return false;
    }

    // The number of the project this knob turns (Ui::knobOf: CLEAR, a controller, a mover). Null: none. Which of them a
    // song or a controller may have, app/SongMoves.h knobAt says.
    virtual const void* value(const Bind& b) const {
        (void)b;
        return nullptr;
    }

    // Turns of knobs with the same number are one step of UNDO, however long between them. 0: not so.
    virtual uint32_t visit(const Bind& b) const {
        (void)b;
        return 0;
    }
    // Another input is about to act: do now what waits for the hand to rest.
    virtual void rest() {}
};

}   // namespace app

#endif
