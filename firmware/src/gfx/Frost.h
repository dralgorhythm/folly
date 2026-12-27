#ifndef __GFX_FROST_H
#define __GFX_FROST_H

#include <stdint.h>

namespace gfx {
class Canvas;

// TEMP held: frost on the glass (gfx/Moments.h says when). `grown` and `melted` 0..1: it melts from its tips, the mist
// last. Over a picture (`scene`) it stays out of the band where our people and animals stand. Never over a text (it
// looks for them in what the page has drawn: call it after the page), nor over a knob's capsule: `capsules`, a bit for
// each that the page has.
void drawFrost(Canvas& cv, float grown, float melted, bool scene, uint8_t capsules);

}   // namespace gfx

#endif
