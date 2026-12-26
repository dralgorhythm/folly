#ifndef __GFX_FROST_H
#define __GFX_FROST_H

#include <stdint.h>

namespace gfx {
class Canvas;

// TEMP held: frost on the glass, as a window has it (gfx/Moments.h says when). Ferns of ice fan out of the four corners, a few small ones creep along the
// sides, and the glass is misted at its very edge. `grown` and `melted` 0..1: it does not melt the way it grew, but its tips go first and the mist last.
// Over a picture (`scene`) it stays out of the band where our people and animals stand; else in the margins, and beside the knobs. Never over a text (it
// looks for them in what the page has drawn), nor over a knob's capsule: `capsules`, a bit for each that the page has.
void drawFrost(Canvas& cv, float grown, float melted, bool scene, uint8_t capsules);

}  // namespace gfx

#endif
