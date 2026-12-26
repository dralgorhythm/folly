#ifndef __GFX_PETS_H
#define __GFX_PETS_H

#include "core/PictureId.h"
#include "gfx/Canvas.h"
#include "gfx/Cast.h"
#include "gfx/Moves.h"

// Fern (a golden retriever), Milo (a black and white cat) and Tiny (a ginger one) in the Worlds: one cast sheet for all eight (tools/art/world_pets.py,
// a picture of its own on the card). They are company, not a reading: nothing a World says depends on them, and without the sheet they are away.
namespace gfx {

constexpr core::UnitId kPetsSheet = core::unit::Pets + kCast;

struct Pets {
    const Backdrop* sheet;   // never null
    Moves moves;
    // How long since the last small thing one of them does of its own accord (a flick, a wag) began: `whose` of `of` takes the turn, else long ago.
    uint32_t turn(uint32_t whose, uint32_t of) const { return moves.slow.n % of == whose ? moves.slow.ms : kMovesLongAgo; }
    bool wags(uint32_t whose = 0, uint32_t of = 1) const { const uint32_t ms = turn(whose, of); return ms < 1200 && ms / 200 % 2 == 0; }
    // `f` of the sheet with its feet at y, its left at x, its `frame`th drawing (they lie side by side, kGap apart)
    void draw(Canvas& cv, Figure f, int frame, int x, int y, int flip = 0, int alpha = 255) const {
        cv.figure(x, y - f.h * Canvas::kPageArt, f.w, f.h, *sheet, f.x + frame * (f.w + kGap), f.y, kMoonlit, 0, flip, alpha);
    }
    static constexpr int kGap = 2;
    static constexpr uint32_t kMoonlit = 0x5c6690;   // the sheet's key colour: a black cat at night
};

namespace pets {   // the sheet's windows, as world_pets.py prints them
constexpr Figure kFernSits{6, 2, 32, 32};        // tail down, tail up, looking up
constexpr Figure kMiloNaps{110, 2, 21, 13};      // on a rim: awake, a blink, looking left
constexpr Figure kTinyNaps{110, 18, 21, 13};     // on a rim: asleep, awake
constexpr Figure kTinyCurled{184, 2, 28, 26};    // from above: breathed out, breathed in
constexpr Figure kMiloBack{6, 40, 14, 8}, kTinyBack{6, 52, 14, 8};   // looking away: left, ahead, right; the same with the tail up
constexpr Figure kMiloFar{110, 40, 10, 9};       // tail up, tail down
constexpr Figure kFernRuns{140, 40, 14, 7};      // two strides
constexpr Figure kFernFar{176, 40, 11, 9};       // sitting: tail down, up
constexpr Figure kFernLies{206, 40, 16, 8};      // head level, looking up with the tail up
constexpr Figure kPostie{6, 70, 11, 15};         // a person, not a pet: standing, two strides, waving twice
constexpr Figure kTinySuns{246, 40, 13, 7};      // tail down, up
constexpr Figure kLizard{6, 88, 50, 31};         // Sandpile's, in rows of kLizardRow: its head from the far heaps to the near ones, up on its arms (half, all the way), its tail thrown up and back
constexpr int kLizardRow = 6, kLizardLooks = 5, kLizardUp = 5, kLizardTail = 7, kLizardTails = 5;
}  // namespace pets

}  // namespace gfx

#endif
