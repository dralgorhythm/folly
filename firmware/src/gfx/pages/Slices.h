#ifndef __GFX_PAGES_SLICES_H
#define __GFX_PAGES_SLICES_H

#include "gfx/pages/Page.h"

namespace gfx::page {

// `pg`: the page's knobs as they are seen now. `smp` is there and cut as `m` says.
void drawSlices(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, const SampleItem& smp, const SliceMap& m,
                const int16_t* pg, float bpm);

}   // namespace gfx::page

#endif
