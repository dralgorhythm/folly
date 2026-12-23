#ifndef __APP_CELL_H
#define __APP_CELL_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/Toast.h"

namespace app {

// One knob as the screen shows it.
struct Cell {
    Str<20> label;
    Text value;
    Str<8> dest;           // the destination note after a step offset, drawn in the accent colour
    Str<16> tag;           // T1..B4, LOCK, INFO, a cost badge
    Toast why = kNoToast;   // why a disabled (dis) cell can't be turned; Ui::turn says it when one is turned

    uint32_t col = 0;      // accent override (0xRRGGBB), 0 = the page accent
    float bar = -1.0f;     // the value bar 0..1, < 0 = none
    bool middle = false;   // the bar starts in its middle: a value with a side
    bool idle = false;     // dimmed (it has no effect in the patch as it stands) but still turnable
    bool idleExempt = false;   // not a per-step datum: the tracker leaves it lit on an empty step (e.g. IN SCALE, a lane setting)
    bool pend = false;     // a sample on show that has not been picked yet (the folder knob has moved)
    bool cuts = false;     // a click is a big step now (the knob key held): the bar is cut into them
    bool dis = false, ro = false, lock = false, warn = false, costTag = false;
};

}  // namespace app

#endif
