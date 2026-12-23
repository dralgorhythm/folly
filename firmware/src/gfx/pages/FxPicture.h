#ifndef __GFX_PAGES_FX_PICTURE_H
#define __GFX_PAGES_FX_PICTURE_H

#include "gfx/Ensemble.h"
#include "gfx/Heard.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/TheatrePlay.h"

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
void drawDuck(Canvas& cv, const UiFrameState& f, float deep, float releaseMs, uint32_t source, uint32_t lane);
// PUNCH's values `v` as what they make of the mix, from `left` to the right edge
void drawPunched(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, int left);
// What a page hears of a lane now, kSounds: of the mix. `page`: which page it is, so that another one starts from silence
Heard hear(const Ui& ui, const UiFrameState& f, uint32_t page, int lane);
// All ten lanes as they stand in the mix and as loud as they are now before their faders, for a gfx::Ensemble. It takes one of them a picture (`but`: not
// this one), or the one asked for, whose spectrum stays in `in`; false: it can't be read
void lanesNow(const Ui& ui, theatre::Player lanes[cap::kLanes], float db[cap::kLanes]);
void takeOne(const Ui& ui, Ensemble& ten, int but);
bool takeLane(const Ui& ui, Ensemble& ten, int lane, uint8_t in[spectrum::kPitches]);
// The pages beside MIX (gfx/pages/MixPage.cpp, app/modes/MixPages.h)
void drawMixPage(Canvas& cv, const Ui& ui, const UiFrameState& f);
// drawEffect's for what a send slot can hold: a place (FxScene.cpp), at any size
void drawFxScene(Canvas& cv, const Ui& ui, const UiFrameState& f, int effect, Box b);

}  // namespace gfx::page

#endif
