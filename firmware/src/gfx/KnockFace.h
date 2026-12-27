#ifndef __GFX_KNOCKFACE_H
#define __GFX_KNOCKFACE_H

#include "app/Finds.h"
#include "app/Knock.h"
#include "app/Thanks.h"

#include "gfx/Canvas.h"
#include "gfx/Moves.h"

// The knock's scene (tools/art/evening.py): a jetty after sunset with you, Fern and a small drum, a house across the water, and our own village dark. What it
// shows is what was played: your lantern, a ring on the water and one more light on our shore for each of your hits, the far window for each of theirs.
namespace gfx {

constexpr int kKnockRings = 8;      // rings on the water at once
constexpr int kShoreLights = 32;    // on our side: each hit of yours lights one, and they stay on
constexpr int kEveningSteps = 4;    // the evening gets darker with every eight of them: a step sends the whole picture again, so there are few

// Lines of evening light that come and go on still water, art pixels: `far` over row `split`, `near` from there on
struct Glint { uint16_t x; uint8_t y, w; };
void glints(Canvas& cv, const Glint* g, int n, float t, int split, uint32_t far, uint32_t near);

struct KnockScene {
    const Backdrop* cast = nullptr;   // the figures' sheet; none on the card: only the lights show
    uint32_t ms = 0;                  // a clock, for the smoke, the water and the fireflies
    uint32_t farMs = kMovesLongAgo;   // since the far window's last hit
    bool farLong = false;             // a hit of their own: the window stays lit longer
    uint32_t ringMs[kKnockRings] = {kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo};   // since each of yours, the last one first
    int hits = 0;                     // how many yours are, all told: your lantern stays on after the first
    int lit = 0;                      // lights on our shore that were on already
    bool farStays = false;            // the far window is on, hit or no hit
    float words = 0.0f;               // how plainly KNOCK BACK stands there, 0..1
};
void drawKnock(Canvas& cv, const KnockScene& s);

// A lamp that a scene has had in a far window all along, brighter by `lit` (app::Ui::farLamp): straight after the backdrop, so all that moves passes before it
constexpr int kLampFull = 2;
void drawFarLamp(Canvas& cv, const Backdrop* scene, int lit);

// The same shore as the way in to FINDS (gfx/pages/Finds.cpp): nobody knocks, and each thing found has lit its light
struct ShoreScene {
    const Backdrop* cast = nullptr;
    uint32_t ms = 0;
    uint32_t found = 0;               // a bit per row of app::kFindRows
    float fresh[app::kFinds] = {};    // 1 as it comes on, 0 a second later
    int picked = 0;                   // has a line round it
};
static_assert(app::kFinds == kShoreLights, "a light for each find");
void drawShore(Canvas& cv, const ShoreScene& s);
// The same evening from across the water (tools/art/porch.py): theirs is the porch we sit on now, and the far light is your lantern
struct PorchScene {
    const Backdrop* cast = nullptr;
    uint32_t ms = 0;
    uint32_t yoursMs = kMovesLongAgo, theirsMs = kMovesLongAgo;   // since your last hit, far off, and theirs
    uint32_t waveMs = kMovesLongAgo;                              // since they began to wave
    float words = 0.0f;
};
void drawPorch(Canvas& cv, const PorchScene& s);
// The credits (app/Thanks.h), late on the same shore: under the word from the start-up picture, or a name, a paper boat with a candle goes out along the far
// light's road for each thank-you, and stays out there with the others. When yours has got there, the far window comes on
struct ThanksScene {
    static constexpr uint32_t kAshore = ~0u;   // a boat that has not gone
    const Backdrop* cast = nullptr;
    uint32_t ms = 0;
    int who = -1;                     // whose name is up, of app::kThanks; -1: the title
    uint32_t whoMs = 0;               // since when
    uint32_t boatMs[app::kThankCount] = {};   // since each went
};
void drawThanks(Canvas& cv, const ThanksScene& s);
const Backdrop* evening(const Backdrop* dusk, int step);   // the shore at that hour, 0..kEveningSteps; null: none on the card

}  // namespace gfx

#endif
