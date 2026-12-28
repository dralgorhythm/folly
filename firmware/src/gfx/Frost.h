#ifndef __GFX_FROST_H
#define __GFX_FROST_H

#include <stdint.h>

namespace gfx {
class Canvas;

// TEMP held: frost on the glass (gfx/Moments.h). `grown` and `melted` 0..1. Over a picture (`scene`) it stays out of
// the band where people and animals stand. Never over a text, which it reads off the canvas: call it after the page.
// Nor over a knob's capsule: `capsules`, a bit for each the page has.
void drawFrost(Canvas& cv, float grown, float melted, bool scene, uint8_t capsules);

}   // namespace gfx

#endif
