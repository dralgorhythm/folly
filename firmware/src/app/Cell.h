#ifndef __APP_CELL_H
#define __APP_CELL_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/Toast.h"

namespace app {

struct Cell {
    Str<20> label;
    Text value;
    Str<8> dest;           // the note after a step offset, in the accent colour
    Str<16> tag;           // T1..B4, LOCK, INFO, a cost badge
    Toast why = kNoToast;   // why a disabled (dis) cell can't be turned; Ui::turn says it

    uint32_t col = 0;      // accent override (0xRRGGBB), 0 = the page accent
    float bar = -1.0f;     // 0..1, < 0 = none
    bool middle = false;   // the bar starts in its middle: a value with a side
    bool idle = false;     // dimmed: no effect in the patch as it stands, but still turnable
    bool pend = false;     // a sample on show, not picked yet
    bool cuts = false;     // a click is a big step now (the knob key held): the bar is cut into them
    bool dis = false, ro = false, lock = false, warn = false, costTag = false;
};

}  // namespace app

#endif
