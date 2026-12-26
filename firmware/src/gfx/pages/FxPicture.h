#ifndef __GFX_PAGES_FX_PICTURE_H
#define __GFX_PAGES_FX_PICTURE_H

#include "gfx/Ensemble.h"
#include "gfx/Heard.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/TheatrePlay.h"

// The effects as pictures: every knob an effect has moves something drawn, and nothing drawn repeats a capsule's number.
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

// PUNCH's values `v` as what they make of the mix, from `left` to the right edge
void drawPunched(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, int left);
// What a page hears of a lane now, kSounds: of the mix. `page`: which page it is, so that another one starts from silence
Heard hear(const Ui& ui, const UiFrameState& f, uint32_t page, int lane);
constexpr int kFootY = 408;           // where a place says something: at its foot, as every message (gfx/Screen.cpp)
// A place in the dark, edge to edge: its effect is off in this Ground, which the title says
void dimmed(Canvas& cv);
// ... and the words that say why
void inTheDark(Canvas& cv, const char* why);
// All ten lanes as they stand in the mix and as loud as they are now before their faders, for a gfx::Ensemble. It takes one of them a picture (`but`: not
// this one), or the one asked for, whose spectrum stays in `in`; false: it can't be read
theatre::Corners meetOf(const int16_t mix[kPunchValues]);   // where the mix's LOW, MID and HIGH meet, and a lane's
theatre::Corners meetOf(const Sound& lane);
void lanesNow(const Ui& ui, theatre::Player lanes[cap::kLanes], float db[cap::kLanes]);
void takeOne(const Ui& ui, Ensemble& ten, int but);
bool takeLane(const Ui& ui, Ensemble& ten, int lane, uint8_t in[spectrum::kPitches]);
// The pages beside MIX (gfx/pages/MixPage.cpp, app/modes/MixPages.h)
void drawMixPage(Canvas& cv, const Ui& ui, const UiFrameState& f);
// The place of what a send slot can hold (FxScene.cpp), over its backdrop
void drawFxScene(Canvas& cv, const Ui& ui, const UiFrameState& f, int effect);
// ... and of one a lane holds, `own` its values (fx/lane/LaneFx.h)
void drawLanePlace(Canvas& cv, const Ui& ui, const UiFrameState& f, int effect, const int16_t* own);

}  // namespace gfx::page

#endif
