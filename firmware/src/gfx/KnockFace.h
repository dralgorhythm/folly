#ifndef __GFX_KNOCKFACE_H
#define __GFX_KNOCKFACE_H

#include "app/Knock.h"

#if DBOY_KNOCK
#include "gfx/Canvas.h"
#include "gfx/Moves.h"

// The knock's scene (tools/art/evening.py): a jetty after sunset with you, Fern and a small drum, a house across the water, and our own village dark. What it
// shows is what was played: your lantern, a ring on the water and one more light on our shore for each of your hits, the far window for each of theirs.
namespace gfx {

constexpr int kKnockRings = 8;      // rings on the water at once
constexpr int kShoreLights = 32;    // on our side: each hit of yours lights one, and they stay on
constexpr int kEveningSteps = 4;    // the evening gets darker with every eight of them: a step sends the whole picture again, so there are few

struct KnockScene {
    const Backdrop* cast = nullptr;   // the figures' sheet; none on the card: only the lights show
    uint32_t ms = 0;                  // a clock, for the smoke, the water and the fireflies
    uint32_t farMs = kMovesLongAgo;   // since the far window's last hit
    bool farLong = false;             // a hit of their own: the window stays lit longer
    uint32_t ringMs[kKnockRings] = {kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo};   // since each of yours, the last one first
    int hits = 0;                     // how many yours are, all told: your lantern stays on after the first
    float words = 0.0f;               // how plainly KNOCK BACK stands there, 0..1
};
void drawKnock(Canvas& cv, const KnockScene& s);
const Backdrop* evening(const Backdrop* dusk, int step);   // the shore at that hour, 0..kEveningSteps; null: none on the card

}  // namespace gfx
#endif

#endif
