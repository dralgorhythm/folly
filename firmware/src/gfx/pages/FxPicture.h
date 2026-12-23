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

// What the slots hold, and PUNCH, in a box; and a row of SLOTS as a scene beside the list: FX_COMP, FX_AMP (INSERT) or FX_PUNCH (MIX, with WIDTH).
void drawEffect(Canvas& cv, const Ui& ui, const UiFrameState& f, int view, Box b, uint32_t acc);
void drawRow(Canvas& cv, const Ui& ui, const UiFrameState& f, int view, uint32_t acc);
// ... and DUCK: `deep` 0..1 is how far it presses the lane at the most
constexpr int kBesideList = 316;   // where a picture beside SLOTS' list begins
void drawDuck(Canvas& cv, const UiFrameState& f, float deep, float releaseMs, uint32_t source, uint32_t lane, int left = kBesideList);
// On MIX's own pages, over the whole width: PUNCH's values `v` as what they make of the mix, and COMP
void drawPunched(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, int left);
void drawMixComp(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc);
// The pages themselves (gfx/pages/MixPage.cpp): app/modes/MixPages.h
void drawMixPage(Canvas& cv, const Ui& ui, const UiFrameState& f);
// drawEffect's for what a send slot can hold: a place (FxScene.cpp), at any size
void drawFxScene(Canvas& cv, const Ui& ui, const UiFrameState& f, int effect, Box b);

}  // namespace gfx::page

#endif
