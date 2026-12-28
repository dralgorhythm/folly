#ifndef __GFX_SCREEN_H
#define __GFX_SCREEN_H

#include "app/Ui.h"
#include "gfx/Canvas.h"

// Records one frame into the canvas; main loop only.
namespace gfx {

// Changes nothing: the caller must settle() the UI first.
void drawScreen(Canvas& cv, const app::Ui& ui);
void drawToast(Canvas& cv, const app::Ui& ui);

}   // namespace gfx

#endif
