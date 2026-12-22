#ifndef __GFX_SCREEN_H
#define __GFX_SCREEN_H

#include "app/Ui.h"
#include "gfx/Canvas.h"

// Draws the panel's screen from the UI state: its geometry, colours and fonts. Records one frame into the canvas; main loop only.
namespace gfx {

// Reads the UI, never changes it: the caller settle()s it first (the pattern may have switched since the last input).
void drawScreen(Canvas& cv, const app::Ui& ui);
void drawToast(Canvas& cv, const app::Ui& ui);   // the toast alone, over the last drawScreen()


}  // namespace gfx

#endif
