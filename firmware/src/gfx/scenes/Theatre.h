#ifndef __GFX_SCENES_THEATRE_H
#define __GFX_SCENES_THEATRE_H

#include "core/PictureId.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Shapes.h"

// The paper theatre: one lane's effects (FX), the whole mix's (MIX) or one effect alone. A ridge is a row of heights, low pitches at the left.
//   front ridge   the sound now
//   hazier ones, aside   DELAY
//   thin banks   REVERB
//   a bar on two ropes   COMP
//   the sun       the lane that presses this one (PUMP)
//   curtain, sign   whose sound: a lane's colour, or gold for everything
// In art pixels but for the ridges' height (High), and solid colours: what stands still sends nothing to the display. Backdrop: tools/art/paper_theatre.py.
namespace gfx {
namespace theatre {

using art::kPx;
constexpr int kAcross = kWidth / kPx;
constexpr int kBase = 137, kEdge = 141, kTallest = 88;     // a ridge's foot, the stage's edge, a ridge's limit under the curtain's hem
using High = uint16_t;                                     // a sheet's height, or the row of its edge, in px
constexpr uint32_t kGold = 0xd8a040, kHem = 0xf4c868, kPaper = 0xfff0d6, kDark = 0x1a1222;

// `bd` with its curtain in colour `c`. null: not on the card.
const Backdrop* inColour(const Backdrop* bd, uint32_t c);

// Draw from front to back: a sheet goes only where nothing before it stands, so no pixel is drawn twice.
class Stage {
   public:
    explicit Stage(Canvas& cv);
    // A sheet of `h`, kAcross heights, cut at kTallest. `rim` 1: the flank to the sun has a lit edge; 2: all of it, where higher than `flat`.
    // [lit0, lit1): columns with a gold edge, the part a knob moves. `calm`: less shade.
    struct Paper { uint32_t c, edge; int rim = 1; int lit0 = 0, lit1 = 0; bool calm = false; int flat = 2; };
    void ridge(const High* h, const Paper& p);
    // The front ridge, `heat` (DRIVE, 0..1) in its edge.
    void front(const High* h, const Paper& p, float heat);
    // REVERB's strip `k`: `up` over its middle a column, half of it under. Call it after the ridges; it stays behind what stood there when keep(k) was called.
    void bank(const uint8_t* up, int middle, int k, uint32_t c);
    void keep(int k);

   private:
    void band(const High* h, int thick, uint32_t c, int over = -1);   // `thick` px down from its edge, where higher than `over`
    static void feet(const High* y, High* at);
    void rim(const High* y, const Paper& p);
    static void leads();
    void seen(uint32_t c, uint32_t lit);
    Canvas& cv_;
    int peak(int x, int h) const;   // the tallest a ridge may be there, clear of the curtain
    static constexpr int kSides = 20, kBanks = 3, kStep = 2;   // the curtain's columns; strips; columns a value of near_
    static constexpr int kLand = 7;   // the least rows of land between two banks
    High top_[kAcross];
    uint8_t roof_[2][kSides];                  // left and right; this and the next in art pixels
    uint8_t near_[kBanks][kAcross / kStep];
};

// `wide` of a range from the middle, leaning `lean` art pixels for each of its height; the feet stay.
struct Stand { float wide = 1.0f, lean = 0.0f; int aside = 0; };
void cut(const float* a, int n, const Stand& s, High* h);
void under(float* a, int n);                                   // scales a range over kTallest down as a whole
int columnOf(float hz, float wide = 1.0f);

// Before the ridges: the sun, `up` 0..1 on its way, `warm` 0..1 in `c`.
inline uint32_t mist(int k) { return mix(0xe4b4a4, 0xf0cdb8, 80 * (k - 1)); }   // the paper of strip `k`, from 1
void sun(Canvas& cv, float up, float warm, uint32_t c);
// After the ridges: COMP's bar, its lower side at row `y`, lit where `h` (may be null) pushes against it.
int barAt(float comp, float top);                              // its row: `top` is the height it holds at `comp` 1; at 0 it is behind the curtain
void bar(Canvas& cv, int y, uint32_t c, const High* h);
void sparks(Canvas& cv, const High* h, float heat, uint32_t runMs);   // DRIVE
void cats(Canvas& cv, const Moves& moves, float where, float dtMs);               // they look `where`, 0..1 across
void sign(Canvas& cv, const char* whose, const char* what, uint32_t c);

}  // namespace theatre
}  // namespace gfx

#endif
