#ifndef __GFX_PAGES_SLEEVE_H
#define __GFX_PAGES_SLEEVE_H

#include "gfx/pages/Page.h"

// A sound as a record sleeve, for SOUNDS and SAVE PRESET.
namespace gfx::page {

// The one under the cursor stands in the middle. Under them the whole crate as a row of tabs.
struct Sleeve {
    const char* name = "";
    Text sub, tag;      // sub: role and engine (or category and length, or where a kit lives); tag: where it is on
    int kind = 0;       // 0 a sound preset, 1 a sample, 2 a kit
    int role = 0;       // app::Role (a sound), the category (a sample)
    uint32_t col = 0;
    uint16_t seed = 0;
    bool on = false;
    const int16_t* data = nullptr;   // a sample's audio, null until it is loaded
    uint32_t len = 0;
};
uint32_t roleColour(int role);
void drawSleeve(Canvas& cv, int x, int y, int w, const Sleeve& s, int dim);
void drawDisc(Canvas& cv, int cx, int cy, int r, uint32_t col, float turn);

}  // namespace gfx::page

#endif
