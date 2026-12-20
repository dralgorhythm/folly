#ifndef __GFX_SCREEN_H
#define __GFX_SCREEN_H

#include "app/Ui.h"
#include "gfx/Canvas.h"

// Draws the panel's screen from the UI state: the mockup's render(), cellsHtml(), mainHtml() and drawViz(), with the mockup's geometry
// (measured in Chrome from docs/mockup/drumboy-panel.html), colours and fonts. Records one frame into the canvas; main loop only.
namespace gfx {

// Reads the UI, never changes it: the caller settle()s it first (the pattern may have switched since the last input).
void drawScreen(Canvas& cv, const app::Ui& ui);

// What the panel shows from power-on until the first drawScreen(): one centred line on black, no hold (start-up is the only wait).
void drawMark(Canvas& cv);

}  // namespace gfx

#endif
