#ifndef __GFX_KNOCKFACE_H
#define __GFX_KNOCKFACE_H

#include "app/Knock.h"

#if DBOY_KNOCK
#include "gfx/Canvas.h"
#include "gfx/Moves.h"

// The knock's scene (tools/art/evening.py): a jetty at sunset with you, Fern and a small drum, and a house across the water. What it shows is only what
// was played: your lantern and a ring on the water for each of your hits, the far window for each of theirs.
namespace gfx {

constexpr int kKnockRings = 8;      // rings on the water at once
constexpr int kEveningSteps = 8;    // from gold to rose: a step sends the whole picture again, so there are few, and each is one the player earned

struct KnockScene {
    const Backdrop* cast = nullptr;   // the figures' sheet; none on the card: only the lights show
    uint32_t ms = 0;                  // a clock, for the windmill and the smoke
    uint32_t farMs = kMovesLongAgo;   // since the far window's last hit
    bool farLong = false;             // a hit of their own: the window stays lit longer
    uint32_t ringMs[kKnockRings] = {kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo};   // since each of yours, the last one first
    bool played = false;              // your lantern stays on once you have knocked
    float words = 0.0f;               // how plainly KNOCK BACK stands there, 0..1
};
void drawKnock(Canvas& cv, const KnockScene& s);
const Backdrop* evening(const Backdrop* gold, int step);   // the shore at that hour, 0..kEveningSteps; null: none on the card

}  // namespace gfx
#endif

#endif
