#ifndef __GFX_SCENES_LAKE_H
#define __GFX_SCENES_LAKE_H

#include "gfx/WaveScratch.h"
#include "gfx/scenes/Shapes.h"

// The evening lake: where the effects of one lane (FX), of the whole mix (MIX) and of one effect alone are shown. One picture (tools/art/evening_lake.py)
// and one wave of light on its water; a page puts on it what its knobs are. The same things mean the same on every page:
//   the wave        the sound. Height is how loud, colour whose it is. It runs to the right, a hit's hard edge first; over the middle is the left ear, under it the right
//   a paler trail   what comes back of it: echoes, a room
//   other bars in it   the lane that presses it (PUMP)
//   two ropes       COMP: no bar goes past them
//   a string of lights   a tone curve; dark while it does nothing
// The still picture is the page's backdrop, core::unit::EveningLake. A page keeps what the water carries as rows of bars (Water), makes of them the heights it draws, and has the wave drawn (wave()).
namespace gfx {
namespace lake {

using art::kPx;
constexpr int kBar = 3 * kPx, kBars = kWidth / kBar + 1;                       // a bar and the gap beside it; across the screen, the last one cut
constexpr int kMid = 113 * kPx, kReach = 19 * kPx;                        // the wave's middle, and its furthest each way: six rows of tiles and no more
constexpr int kShore = 87 * kPx, kLampY = 65 * kPx, kNear = 146 * kPx;   // where poles and the fire stand; a lamp of a tone left as it is; the near edge, over the footer
constexpr int kLampReach = 14 * kPx;                                           // how far a lamp goes up or down
constexpr int kStreams = 12, kStreamBars = kBars / 2;
constexpr int kKnobX[4] = {43 * kPx, 121 * kPx, 199 * kPx, 277 * kPx};   // count-ok: the four knobs of a row, a thing under or over its own
constexpr uint32_t kInk = 0x141a34, kLamp = 0xffe2a4, kStone = 0x8b8198, kPale = 0xfff6de, kGold = 0xface82, kWater = 0x3d4d7c, kDeep = 0x2b3866;

// How high a level of 0..1 of full scale stands, 0..1: loud and quiet both to be seen.
float seen(float level);

// What the water has carried: a value 0..127 a bar, the newest first. It goes on by whole bars, so all that is inside the wave stands still for the
// display. Kept in gWaves, as only one page is on the screen: opening another page empties it.
class Water {
   public:
    // `key`: whose water this is. `runs`: sound goes on it; else it stands as it was.
    Water(uint32_t key, uint32_t nowMs, bool runs);
    bool opened() const { return opened_; }   // empty: another page, or another lane, was on show
    int came() const { return came_; }        // the bars since the last picture
    int8_t* row(int i) const;                 // 0..2, kBars long
    int8_t* stream(int i) const;              // 0..kStreams - 1, kStreamBars long: a lane on its way into the mix
    void bring(int8_t* bars, int n, float height) const;   // the new bars of a row of n, up or down to `height` (0..1)

   private:
    bool opened_ = false;
    int came_ = 0;
};

// The wave: `up` and `down` its heights in pixels, a bar each, kBars of them, the newest at the left. `pale`: how much of each is light at the core.
// `joined`: bars that stand together without a gap (RATE). From bar `from` on.
struct Ink { uint32_t c; float pale = 0.62f; int joined = 1, from = 0; };
void wave(Canvas& cv, const uint8_t* up, const uint8_t* down, const Ink& ink);
// COMP's two ropes, `top` pixels from the middle, lit as hard as they press now (0..1).
void ropes(Canvas& cv, float top, float press, int x0 = 0);

// A string of lights over the lake, its height at a few places: a tone curve. It goes through them in one soft line, and swings when a knob turned.
struct Knot { int x; float up; };   // up: -1..1, of kLampReach
void lights(Canvas& cv, const Knot* knots, int n, bool lit, const scenes::Turn& turn, int y = kLampY);
int lightY(float up, int y = kLampY);   // where a knot hangs
void pole(Canvas& cv, int x, int y = kLampY);   // with a notch where a lamp that does nothing hangs
void lantern(Canvas& cv, int x, float up, int r, const scenes::Turn& turn, int y = kLampY);   // a lamp on its knot, `r` pixels, dark at 0

// DRIVE: a fire on a raft, `size` 1 at the far shore or up to 3 near by; it leans and flares with the lane's hits.
void fire(Canvas& cv, int x, int y, float drive, int size, const Moves& m);
void lighthouse(Canvas& cv, int x, float light);            // DELAY's mark at the near edge, its lamp as bright as the echo that comes back now
void mountains(Canvas& cv, int x, float mist, uint32_t runMs);   // REVERB's: the mist between them

}  // namespace lake
}  // namespace gfx

#endif
