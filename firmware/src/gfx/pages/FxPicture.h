#ifndef __GFX_PAGES_FX_PICTURE_H
#define __GFX_PAGES_FX_PICTURE_H

#include "gfx/pages/Page.h"

// The effects as pictures: every knob an effect has moves something drawn, and nothing drawn repeats a capsule's number. A picture fits any box
// (the FX page's one large, the setup row's two halves, the desk's three small).
namespace gfx::page {

struct Box { int x, y, w, h; };
constexpr uint32_t kBox = 0x18140f;   // what a picture is drawn on

// COLOUR's filter (engines/Colour.h; PUNCH runs the same one): `filter` and `reso` as its knobs store them
struct FilterShape {
    bool on, highPass;
    float hz, q;
    FilterShape(int filter, int reso);
    float db(float at, float octaves = 0.0f) const;   // the response at a frequency, with the cutoff moved by `octaves`
};
constexpr float kLowestHz = 20.0f, kOctavesShown = 10.0f;   // the ear's range, left to right
float hzAt(float across);     // 0..1 across the picture
float acrossOf(float hz);

// Drive: the harmonics it adds, as bristles standing on a curve, one `every` so many pixels
void bristles(Canvas& cv, int x0, const int16_t* ys, int n, float drive, int top, uint32_t c, int every = 12);

// The lane on screen sent a hit into the slots `age` ago: what comes back `at` ms after it is sounding now
bool sounding(const UiFrameState& f, float at, float lasts);

void drawEffect(Canvas& cv, const Ui& ui, const UiFrameState& f, int view, Box b, uint32_t acc);
// The same for what a send slot can hold, as a place (FxScene.cpp): the slot's own row
void drawFxScene(Canvas& cv, const Ui& ui, const UiFrameState& f, int effect, Box b, uint32_t acc);

}  // namespace gfx::page

#endif
