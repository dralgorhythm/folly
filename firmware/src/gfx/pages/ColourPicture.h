#ifndef __GFX_PAGES_COLOUR_PICTURE_H
#define __GFX_PAGES_COLOUR_PICTURE_H

#include "gfx/pages/Page.h"

namespace gfx::page {

struct ColourRoom {
    float repeatMs;     // how far apart the DELAY slot's repeats are
    float deepest;      // the furthest DUCK's source pushes, 0..1 (UiFrameState::duck: now)
    uint32_t ducker;    // the colour of the lane that pushes
};
void drawColour(Canvas& cv, const UiFrameState& f, const int16_t* v, const ColourRoom& room, uint32_t acc);
void drawGrit(Canvas& cv, const UiFrameState& f, const int16_t* pg, bool loops, uint32_t acc);   // `loops`: PLAY is at LOOP
void drawSampAmp(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* pg, uint32_t acc);   // the sampler's

}  // namespace gfx::page

#endif
