#ifndef __GFX_CAST_H
#define __GFX_CAST_H

#include "gfx/Backdrop.h"

// The figures of a scene (a fox, a tree, a drum) are painted, like its backdrop, and live beside it on the card, not in flash: one sheet a scene, a
// stored picture like any other (gfx/Backdrop.h) under the scene's unit id + kCast, painted by tools/art/cast.py. Canvas::figure draws a window of it,
// its key colours in the lane's. No sheet on the card: the scene plays without its figures.
namespace gfx {

constexpr core::UnitId kCast = 1000;   // over every unit's id: a file number, never a unit
struct Figure { int16_t x, y, w, h; };   // its window of the sheet, in stored pixels

}  // namespace gfx

#endif
