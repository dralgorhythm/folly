#pragma once
#include <math.h>

#include "gfx/Bench.h"
#include "gfx/Canvas.h"
#include "gfx/Cast.h"
#include "gfx/scenes/Shapes.h"

// The bakery: what Folly hears is piped on a cake a bar long, as high as it is loud. LIVE's page and REC's.
namespace gfx::scenes::bakery {

// Art pixels, as painted (tools/art/bakery.py): the bar on the cake, the icing's foot and how high it goes
constexpr int kLeft = 118, kApart = 12, kRight = kLeft + 16 * kApart, kFoot = 112, kUp = 23;
constexpr int kCol = 2;   // screen pixels a column of Icing: finer than the room, for the sound is read off it
static_assert(Icing::kStep * kCol == kApart * kPx, "a step is as wide on the cake as on its board");
inline float colX(float col) { return (float)(kLeft * kPx) + col * (float)kCol; }   // on the screen
constexpr float kGood = 0.56f;   // of kUp, the line on the cake: a sound that reaches it is loud enough
constexpr uint32_t kDark = 0x14142c, kCream = 0xf0dcc0, kGold = 0xe8b868, kBrass = 0xc88850, kBrown = 0x6e5048,
                   kChocolate = 0x4a2430, kSponge = 0xc07a3c, kRed = 0xff5a30;

inline void art(Canvas& cv, int x0, int y0, int x1, int y1, uint32_t c, int alpha = 255) {
    if (x1 > x0 && y1 > y0) cv.fill(x0 * kPx, y0 * kPx, (x1 - x0) * kPx, (y1 - y0) * kPx, c, alpha);
}

constexpr float kLeastDb = -60.0f, kTooLoudDb = -1.5f;
inline float peakDb(float peak) { return peak > 0.001f ? 20.0f * log10f(peak) : kLeastDb; }

// A piece of the cake that stands up out of it: columns `from` to `to` on whole art pixels, `up` of those
struct Slice {
    int from = 0, to = 0, up = 0;
    int over(int col) const { return col >= from && col < to ? up : 0; }
};
void lifted(Canvas& cv, const Backdrop& room, const Slice& s, uint32_t lane);
void icing(Canvas& cv, const Backdrop* cast, const Bench& bench, float stepMs, const Slice& s);
// Where a lane, or a take, plays from: a knife whose point is there, its edge first
struct Knife {
    static constexpr int kCols = 12;   // its blade is as wide
    int up = 0;   // art pixels the cake under its point stands up
    int beside = 0;   // that the cake does where its blade is
    int deep = 0;   // that its point is in the cake; below 0: over it
    bool back = false;
    uint32_t c = 0;   // its handle's
};
void knife(Canvas& cv, float col, const Knife& k);

struct Bag {
    uint32_t c = 0;   // its label's; 0: none, the line input
    int side = 0;   // -1: only its left half is full, 1: the right one
    float open = 0.3f;   // its nozzle, 0..1
};
void bag(Canvas& cv, const Backdrop& cast, const Bench& bench, float stepMs, const Bag& b);
// The baker follows the bag, pushes it off at the bar line and shuts their eyes at jam; Fern looks up for jam only.
void people(Canvas& cv, const Backdrop& cast, const Bench& bench, float stepMs, const Moves& m);

// The scale on the counter shows how far a note is from in tune, and lies empty without one. `words`: under it there is
// room for them
void scale(Canvas& cv, const Tuner& t, bool words);

// Lines on the cake where THRESHOLD is, of `level` (Icing::level)
void threshold(Canvas& cv, float level);
// REC's: the bars in the window, `all` of the shelf's from `first` on. `from`, `n`: the ones that count; `kept`: ms
// since they were, below 0: they aren't
struct Trays {
    int first, all, from, n;
    float kept;
    int sounding;   // a place, or -1
};
void window(Canvas& cv, const Shelf& on, const Trays& t);
enum Lamp : uint8_t { Off, Waits, Records, Asks };
// the lamp by the window and the cake's board, `part` (0..1) of the wait gone
void lamp(Canvas& cv, Lamp l, float part);
void hatch(Canvas& cv, bool open);
void timer(Canvas& cv, int quarters);
// Under the cake: the lane it goes to, or with `three` (0..1, as they are laid from the left) its three
void cloth(Canvas& cv, uint32_t lane, const uint32_t lanes[3], float three);

}   // namespace gfx::scenes::bakery
