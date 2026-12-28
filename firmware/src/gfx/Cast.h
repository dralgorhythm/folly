#ifndef __GFX_CAST_H
#define __GFX_CAST_H

#include "gfx/Backdrop.h"

// A scene's figures, one sheet a scene (gfx/Backdrop.h) under the scene's unit id + kCast, painted by
// tools/art/cast.py. Without its sheet the scene plays without figures.
namespace gfx {

// a file number, never a unit: unit ids must stay below it in both of their ranges (core/Id.h; tests/core/check_ids.py)
constexpr core::UnitId kCast = 1000;
struct Figure {
    int16_t x, y, w, h;
};   // its window of the sheet, in stored pixels

}   // namespace gfx

#endif
