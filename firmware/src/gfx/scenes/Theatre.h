#ifndef __GFX_SCENES_THEATRE_H
#define __GFX_SCENES_THEATRE_H

#include "core/PictureId.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Shapes.h"

// The paper theatre: where the effects of one lane (FX), of the whole mix (MIX) and of one effect alone are shown. The mountains are the sound: a
// ridge is a row of heights, low pitches at the left and high ones at the right. The same things mean the same on every page:
//   the front ridge    the sound now
//   the same ridge again, a step to the side, hazier  an echo of it (DELAY)
//   thin banks between them   what still rings (REVERB)
//   a bar on two ropes   COMP: nothing gets past it
//   the sun            the lane that presses this one (PUMP)
//   curtain and sign   whose sound it is: a lane's colour, or gold for everything
// The still part is the page's backdrop, core::unit::Theatre (tools/art/paper_theatre.py). Everything here is in art pixels (gfx/ArtPixel.h), but for
// how high the sound stands (High), and in solid colours, so what stands still sends nothing to the display.
namespace gfx {
namespace theatre {

using art::kPx;
constexpr int kAcross = kWidth / kPx;                      // the columns of a ridge
constexpr int kBase = 137, kEdge = 141, kTallest = 88;     // a ridge's foot, the stage's edge, and how tall one may be: under the curtain's hem
using High = uint16_t;                                     // how high a sheet stands, or the row of its edge, in px. It is cut straight from one art pixel to the next
constexpr uint32_t kGold = 0xd8a040, kHem = 0xf4c868, kPaper = 0xfff0d6, kDark = 0x1a1222;

// The theatre `bd` with its curtain in colour `c`: the page's backdrop. null: not on the card.
const Backdrop* inColour(const Backdrop* bd, uint32_t c);

// What stands on the stage, drawn from the front to the back. A sheet goes only where nothing before it stands, so no pixel is drawn twice.
class Stage {
   public:
    explicit Stage(Canvas& cv);
    // One sheet of cut paper, `h` its heights over the stage, kAcross of them, cut at kTallest: its foot is in shade, and what stands before it throws a
    // shadow on it. `rim`: whether the flank to the sun has a lit edge. [lit0, lit1): the columns
    // whose edge is gold, the part a knob moves. `rim` 2: its whole edge is lit, where it is higher than `flat`. `calm`: less shade, it stays in the background
    struct Paper { uint32_t c, edge; int rim = 1; int lit0 = 0, lit1 = 0; bool calm = false; int flat = 2; };
    void ridge(const High* h, const Paper& p);
    // The front ridge: the same, with DRIVE's heat in its edge (0..1).
    void front(const High* h, const Paper& p, float heat);
    // REVERB: a torn strip of white paper, `up` over its middle a column and about half of it under, with its shadow below. `k`: which one. It lies over
    // what stands there, so it comes after the ridges, and behind what stood on the stage when `keep` was called for it.
    void bank(const uint8_t* up, int middle, int k, uint32_t c);
    void keep(int k);

   private:
    void band(const High* h, int thick, uint32_t c, int over = -1);   // `thick` px of a ridge from its edge down, where it is higher than `over`
    static void feet(const High* y, High* at);
    void rim(const High* y, const Paper& p);
    static void leads();
    void seen(uint32_t c, uint32_t lit);   // gColumns, a column an art pixel: to the frame's list, less what is hidden
    Canvas& cv_;
    int peak(int x, int h) const;   // how tall a ridge may be there: no higher than its limit, nor into the curtain at the sides
    static constexpr int kSides = 20, kBanks = 3, kStep = 2;   // the curtain's columns; what is nearer than a bank, a row for so many columns
    static constexpr int kLand = 7;   // rows of land between two banks, at least
    High top_[kAcross];                        // the row from which a column is taken
    uint8_t roof_[2][kSides];                  // count-ok: left and right; this and the next in art pixels
    uint8_t near_[kBanks][kAcross / kStep];
};

// How a range of heights stands on the stage: as wide as `wide` of it from the middle, and leaning to a side, `lean` art pixels for each of its height.
// The feet stay, a point moves, and what leans over is solid under it.
struct Stand { float wide = 1.0f, lean = 0.0f; int aside = 0; };
void cut(const float* a, int n, const Stand& s, High* h);   // `n` heights, low pitches first, to kAcross columns
void under(float* a, int n);                                   // a range that would go over kTallest is made lower as a whole: its peaks stay peaks
int columnOf(float hz, float wide = 1.0f);                     // where a pitch stands

// Behind the ridges (so before them): the sun, `up` 0..1 on its way, `warm` 0..1 in `c`.
inline uint32_t mist(int k) { return mix(0xe4b4a4, 0xf0cdb8, 80 * (k - 1)); }   // the paper of strip `k`, from 1: the evening is on it, so that the sun stays the brightest
void sun(Canvas& cv, float up, float warm, uint32_t c);
// Over them: COMP's bar, its lower side at row `y`; it lights where `h` pushes against it. `h` may be null. Over the hem it hangs behind the curtain.
int barAt(float comp, float top);                              // the row it hangs at: let go, it goes up behind the curtain. `top`: the height it holds at 1
void bar(Canvas& cv, int y, uint32_t c, const High* h);
void sparks(Canvas& cv, const High* h, float heat, uint32_t runMs);   // DRIVE
void cats(Canvas& cv, const Moves& moves, float where, float dtMs);               // the two in the first row: an ear at a hit now and then, a tail, and they look `where`, 0..1 across
void sign(Canvas& cv, const char* whose, const char* what, uint32_t c);  // the board that hangs over the stage

}  // namespace theatre
}  // namespace gfx

#endif
