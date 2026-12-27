// What UNDO keeps (app/Undo.h).
#pragma once

#include "core/Capacity.h"

namespace cap {

constexpr int kUndoGestures   = 256;   // presses and turns UNDO can take back; the oldest goes
constexpr int kUndoRing       = 213 * 1024;   // bytes of what they changed: must hold at least a whole project
constexpr int kUndoName       = 32;    // a gesture's name in UNDONE: @, with its end

}  // namespace cap
