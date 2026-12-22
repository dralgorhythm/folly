#ifndef __GFX_SCENES_SHAPES_H
#define __GFX_SCENES_SHAPES_H

#include <math.h>

#include "gfx/ArtPixel.h"

// What the scenes share. Their marks are an art pixel (3 px) thick like the backdrops, but placed to the screen pixel, so a slow one glides and a
// knob's every click moves it.
namespace gfx {
namespace scenes {

using art::kPx;
constexpr float kPi = 3.14159265f;
constexpr float kDb60 = 6.9078f;   // exp(-kDb60) is -60 dB: how every DECAY is given

inline int nearest(float v) { return (int)floorf(v + 0.5f); }
inline float root4(float v) { return sqrtf(sqrtf(v)); }   // a time as a distance: 1 ms and 4 s both to be seen, and a click near the top still a pixel
inline float turns(float ms) { return log1pf(ms * 0.05f); }   // a time as an angle, 0..6: it goes on by as much each click, as the knob does (app/KnobTravel.h)

// A filled round, `rx` by `ry` (at most 216), in columns an art pixel wide. It works them out in gColumns (gfx/WaveScratch.h), as every wide curve
// here does: the stack has no room for them (tools/stack_check.py). So fill one, draw it, and only then start the next.
void round(Canvas& cv, int cx, int cy, float rx, float ry, uint32_t c);

}  // namespace scenes
}  // namespace gfx

#endif
