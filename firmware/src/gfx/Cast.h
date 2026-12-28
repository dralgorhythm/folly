#ifndef __GFX_CAST_H
#define __GFX_CAST_H

#include "gfx/Backdrop.h"

// The figures of a scene, on the card: one sheet a scene (gfx/Backdrop.h) under the scene's unit id + kCast, painted by
// tools/art/cast.py. Its blank last rows are not stored (Backdrop::stored). No sheet on the card: the scene plays
// without its figures.
namespace gfx {

// a file number, never a unit: unit ids must stop short of it in both of their ranges (core/Id.h;
// tests/core/check_ids.py)
constexpr core::UnitId kCast = 1000;
struct Figure {
    int16_t x, y, w, h;
};   // its window of the sheet, in stored pixels

}   // namespace gfx

#endif
