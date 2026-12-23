#ifndef __GFX_SCENES_THEATRE_H
#define __GFX_SCENES_THEATRE_H

#include "gfx/WaveScratch.h"
#include "gfx/scenes/Shapes.h"

// The paper theatre: where the effects of one lane (FX), of the whole mix (MIX) and of one effect alone are shown. The mountains are the sound: a
// ridge is a row of heights, low pitches at the left and high ones at the right. The same things mean the same on every page:
//   the front ridge    the sound now
//   the same ridge again, a step to the side, paler   an echo of it (DELAY)
//   thin banks between them   what still rings (REVERB)
//   a bar on two ropes   COMP: nothing gets past it
//   the sun            the lane that presses this one (PUMP)
//   curtain and sign   whose sound it is: a lane's colour, or gold for everything
// The still part is the page's backdrop, core::unit::Theatre (tools/art/paper_theatre.py). Everything here is in art pixels (gfx/ArtPixel.h) and in
// solid colours, so what stands still sends nothing to the display.
namespace gfx {
namespace theatre {

using art::kPx;
constexpr int kAcross = kWidth / kPx;                      // the columns of a ridge
constexpr int kBase = 137, kEdge = 141, kTallest = 80;     // a ridge's foot, the stage's edge, and how tall one may be: under the curtain's hem
constexpr uint32_t kGold = 0xd8a040, kHem = 0xf4c868, kPaper = 0xfff0d6, kDark = 0x1a1222;

// The theatre `bd` with its curtain in colour `c`: the page's backdrop. null: not on the card.
const Backdrop* inColour(const Backdrop* bd, uint32_t c);

// What stands on the stage, drawn from the front to the back. A sheet goes only where nothing before it stands, so no pixel is drawn twice.
class Stage {
   public:
    explicit Stage(Canvas& cv);
    // One sheet of cut paper, `h` its heights over `base`, kAcross of them, cut at kTallest. `rim`: how thick its lit edge is.
    struct Paper { uint32_t c, edge; int rim = 1; };
    void ridge(const uint8_t* h, const Paper& p, int base = kBase);
    // The front ridge: the same, with snow over `snow` and DRIVE's heat in its edge (0..1). [lit0, lit1): columns whose edge is gold, the part a knob moves.
    void front(const uint8_t* h, const Paper& p, float heat, int snow, int lit0 = 0, int lit1 = 0);
    // REVERB: a thin bank of mist, `up` over its middle a column and about half of it under. `k`: which one, they drift apart.
    void bank(const uint8_t* up, int middle, int k, uint32_t runMs, uint32_t c);
    int top(int x) const { return top_[x]; }   // the row from which column x is taken

   private:
    void band(const uint8_t* h, int from, int rows, int x0, int x1, uint32_t c);   // `rows` of a ridge from `from` under its edge
    Canvas& cv_;
    int peak(int x, int h) const;   // how tall a ridge may be there: no higher than its limit, nor into the curtain at the sides
    static constexpr int kSides = 20;
    uint8_t top_[kAcross], roof_[2][kSides];   // count-ok: left and right
};

// Behind the ridges (so before them): the sun, `up` 0..1 on its way, `warm` 0..1 in `c`.
void sun(Canvas& cv, float up, float warm, uint32_t c);
// Over them: COMP's bar, its lower side at row `y`; it lights where `h` pushes against it. `h` may be null.
void bar(Canvas& cv, int y, uint32_t c, const uint8_t* h);
void sparks(Canvas& cv, const uint8_t* h, float heat, uint32_t runMs);   // DRIVE
void sign(Canvas& cv, const char* whose, const char* what, uint32_t c);  // the board that hangs over the stage

}  // namespace theatre
}  // namespace gfx

#endif
