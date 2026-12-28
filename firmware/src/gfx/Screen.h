#ifndef __GFX_SCREEN_H
#define __GFX_SCREEN_H

#include "app/Ui.h"
#include "gfx/Canvas.h"

// Records one frame into the canvas; main loop only.
namespace gfx {

// Reads the UI, never changes it: the caller must settle() it first (the pattern may have switched since the last
// input).
void drawScreen(Canvas& cv, const app::Ui& ui);
void drawToast(Canvas& cv, const app::Ui& ui);   // the toast alone, over the last drawScreen()

}   // namespace gfx

#endif
