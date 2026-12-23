#ifndef __GFX_PAGES_LANE_FX_H
#define __GFX_PAGES_LANE_FX_H

#include "gfx/pages/Page.h"

namespace gfx::page {

const Backdrop* laneFxBackdrop(const Ui& ui);
void drawLaneFx(Canvas& cv, const Ui& ui, const UiFrameState& f);   // FX: the lane picked, on the paper theatre's stage

}  // namespace gfx::page

#endif
