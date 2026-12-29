#ifndef __GFX_PETS_H
#define __GFX_PETS_H

#include "core/PictureId.h"
#include "gfx/Canvas.h"
#include "gfx/Cast.h"
#include "gfx/Moves.h"

// Fern (a dog), Milo (a black and white cat), Tiny (a ginger one) and Charlie (a gecko) in the Worlds, off one cast
// sheet (tools/art/world_pets.py). Without it they are away; nothing a World says may depend on them.
namespace gfx {

constexpr core::UnitId kPetsSheet = core::unit::Pets + kCast;

struct Pets {
    const Backdrop* sheet;   // never null
    Moves moves;
    // Since the last small thing (a flick, a wag) began, if it is the turn of `whose` of `of`; else long ago.
    uint32_t turn(uint32_t whose, uint32_t of) const {
        return moves.slow.n % of == whose ? moves.slow.ms : kMovesLongAgo;
    }
    bool wags(uint32_t whose = 0, uint32_t of = 1) const {
        const uint32_t ms = turn(whose, of);
        return ms < 1200 && ms / 200 % 2 == 0;
    }
    // Feet at y, left side at x; `frame`: which drawing.
    void draw(Canvas& cv, Figure f, int frame, int x, int y, int flip = 0, int alpha = 255) const {
        cv.figure(x, y - f.h * Canvas::kPageArt, f.w, f.h, *sheet, f.x + frame * (f.w + kGap), f.y, kMoonlit, 0, flip,
                  alpha);
    }
    static constexpr int kGap = 2;
    static constexpr uint32_t kMoonlit = 0x5c6690;   // the sheet's key colour
};

namespace pets {   // the sheet's windows, as world_pets.py prints them
constexpr Figure kFernSits{6, 2, 32, 32};   // tail down, tail up, looking up
constexpr Figure kMiloNaps{110, 2, 21, 13};   // on a rim: awake, a blink, looking left
constexpr Figure kTinyNaps{110, 18, 21, 13};   // on a rim: asleep, awake
constexpr Figure kTinyCurled{184, 2, 28, 26};   // from above: breathed out, breathed in
// looking away: left, ahead, right; the same with the tail up
constexpr Figure kMiloBack{6, 40, 14, 8}, kTinyBack{6, 52, 14, 8};
constexpr Figure kMiloFar{110, 40, 10, 9};   // tail up, tail down
constexpr Figure kFernRuns{140, 40, 14, 7};   // two strides
constexpr Figure kFernFar{176, 40, 11, 9};   // sitting: tail down, up
constexpr Figure kFernLies{206, 40, 16, 8};   // head level, looking up with the tail up
constexpr Figure kPostie{6, 70, 11, 15};   // a person: standing, two strides, waving twice
constexpr Figure kTinySuns{246, 40, 13, 7};   // tail down, up
// Charlie, in rows of kGeckoRow: its head, far to near; its tongue out (half, all the way); its tail thrown up and back
constexpr Figure kGecko{6, 86, 50, 31};
constexpr int kGeckoRow = 6, kGeckoLooks = 5, kGeckoLick = 5, kGeckoTail = 7, kGeckoTails = 5;
}   // namespace pets

}   // namespace gfx

#endif
