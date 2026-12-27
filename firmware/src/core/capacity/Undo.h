// What UNDO keeps (app/Undo.h).
// A capacity few files size themselves by has its own header here, so raising it rebuilds those files and not the firmware
// (core/Capacity.h has the ones a project's layout or the clock is made of, and the rule).
#pragma once

#include "core/Capacity.h"

namespace cap {

constexpr int kUndoGestures   = 256;   // presses and turns UNDO can take back (app/Undo.h, design L20); the oldest goes
constexpr int kUndoRing       = (cap::kWorldSlots > 2 ? 213 : 209) * 1024;   // bytes of what they changed: at least a whole project's
constexpr int kUndoName       = 32;    // a gesture's name in UNDONE: @, with its end

}  // namespace cap
