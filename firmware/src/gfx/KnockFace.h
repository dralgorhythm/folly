#ifndef __GFX_KNOCKFACE_H
#define __GFX_KNOCKFACE_H

#include "app/Finds.h"
#include "app/Knock.h"
#include "app/Thanks.h"

#include "gfx/Canvas.h"
#include "gfx/Moves.h"

// The knock's scene (tools/art/evening.py): a light on our shore for each of your hits, the far window for each of theirs.
namespace gfx {

constexpr int kKnockRings = 8;
constexpr int kShoreLights = 32;    // each hit of yours lights one, and they stay on
constexpr int kEveningSteps = 4;    // a step sends the whole picture again, so there are few

// Art pixels: `far` over row `split`, `near` from there on.
struct Glint { uint16_t x; uint8_t y, w; };
void glints(Canvas& cv, const Glint* g, int n, float t, int split, uint32_t far, uint32_t near);

struct KnockScene {
    const Backdrop* cast = nullptr;   // none on the card: only the lights show
    uint32_t ms = 0;
    uint32_t farMs = kMovesLongAgo;   // since the far window's last hit
    bool farLong = false;             // a hit of their own: the window stays lit longer
    uint32_t ringMs[kKnockRings] = {kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo};   // since each of yours, the last one first
    int hits = 0;
    int lit = 0;
    bool farStays = false;
    float words = 0.0f;               // how plainly KNOCK BACK stands there, 0..1
};
void drawKnock(Canvas& cv, const KnockScene& s);

// Brighter by `lit` (app::Ui::farLamp). Call it straight after the backdrop, so all that moves passes before it.
constexpr int kLampFull = 2;
void drawFarLamp(Canvas& cv, const Backdrop* scene, int lit);

// The way in to FINDS (gfx/pages/Finds.cpp).
struct ShoreScene {
    const Backdrop* cast = nullptr;
    uint32_t ms = 0;
    uint32_t found = 0;               // a bit per row of app::kFindRows
    float fresh[app::kFinds] = {};    // 1 as it comes on, 0 a second later
    int picked = 0;                   // has a line round it
};
static_assert(app::kFinds == kShoreLights, "a light for each find");
void drawShore(Canvas& cv, const ShoreScene& s);
// From across the water (tools/art/porch.py): the far light is your lantern.
struct PorchScene {
    const Backdrop* cast = nullptr;
    uint32_t ms = 0;
    uint32_t yoursMs = kMovesLongAgo, theirsMs = kMovesLongAgo;   // since your last hit, and theirs
    uint32_t waveMs = kMovesLongAgo;                              // since they began to wave
    float words = 0.0f;
};
void drawPorch(Canvas& cv, const PorchScene& s);
// The credits (app/Thanks.h): a paper boat goes out for each thank-you.
struct ThanksScene {
    static constexpr uint32_t kAshore = ~0u;   // a boat that has not gone
    const Backdrop* cast = nullptr;
    uint32_t ms = 0;
    int who = -1;                     // whose name is up, of app::kThanks; -1: the title
    uint32_t whoMs = 0;
    uint32_t boatMs[app::kThankCount] = {};
};
void drawThanks(Canvas& cv, const ThanksScene& s);
const Backdrop* evening(const Backdrop* dusk, int step);   // the shore at that hour, 0..kEveningSteps; null: none on the card

}  // namespace gfx

#endif
