#pragma once
#include <math.h>

#include "gfx/Bench.h"
#include "gfx/Canvas.h"
#include "gfx/Cast.h"
#include "gfx/scenes/Shapes.h"

// The bakery: what Folly hears comes out of the oven and lies on a bench a bar long, warm while it is new. LIVE's page.
namespace gfx::scenes::bakery {

// Art pixels, as painted (tools/art/bakery.py): the bench's 16 places and its three rows, the low sounds at the back
constexpr int kLeft = 118, kApart = 12, kRight = kLeft + 16 * kApart, kRow[Bench::kBands] = {108, 121, 133},
              kFront = 139;
constexpr float kLong = 2.5f;   // steps: a sound held that long is one long loaf
constexpr float kTooLoud = 0.95f;   // of full scale
inline float placeX(float step) { return (float)kLeft + (float)kApart * (step + 0.5f); }

inline void art(Canvas& cv, int x0, int y0, int x1, int y1, uint32_t c, int alpha = 255) {
    if (x1 > x0 && y1 > y0) cv.fill(x0 * kPx, y0 * kPx, (x1 - x0) * kPx, (y1 - y0) * kPx, c, alpha);
}

// How a sound looks: as it cools, under the lamp, too loud, just begun.
enum Bake : uint8_t { Fresh, Warm, Tepid, Cold, Lit, Burnt, Charred, Dough, kBakes };
inline Bake cooled(float ago) { return ago < 4.0f ? Fresh : ago < 8.0f ? Warm : ago < 12.0f ? Tepid : Cold; }

constexpr float kLeastDb = -60.0f, kTooLoudDb = -1.5f;
inline float peakDb(float peak) { return peak > 0.001f ? 20.0f * log10f(peak) : kLeastDb; }
float toLevel(float db);   // how high the oven shows it: the most room where hits are

// What Folly hears, in the oven: the light behind the glass is as high as it is loud now, the dough as the loudest just
// before. Loud comes at once and lingers, so GAIN is set by the dough.
struct Oven {
    float db = kLeastDb;
    float barMs = 2000.0f;   // it lingers that long
    uint32_t c = 0;   // 0: as an oven glows
    int side = 0;   // -1: only the left tin, 1: the right one
};
struct Baking {
    float rise;   // of the dough, 0..1; 0 when it burns
    bool burns;   // too loud
};
Baking oven(Canvas& cv, const Oven& in, float dtMs);
void burst(Canvas& cv);   // what is too loud, up through the door: after oven() and what is on its front

enum Pose : uint8_t { Rests, Blinks, Looks, Watches, Turns, Starts };
void baker(Canvas& cv, const Backdrop& cast, Pose pose);
void hands(Canvas& cv, const Backdrop& cast, Pose pose);   // over the bread
void fern(Canvas& cv, const Backdrop& cast, float rise);   // her nose goes up with the dough

// `lit`: a thing's index, or -1; a held sound is lit only round art column `lampX`
void bread(Canvas& cv, const Backdrop& cast, const Bench& bench, float stepMs, int lit, float lampX);
void runner(Canvas& cv, float step);

// REC's: what the bars before left on the shelf over the bench. `from`, `n`: the ones that count, on a tray in the
// lane's colour. `sounding`: a place, or -1
void shelf(Canvas& cv, const Shelf& on, int from, int n, uint32_t lane, int sounding);
void threshold(Canvas& cv, float level);   // a bar across the glass, where the light of that level ends
void gasTap(Canvas& cv, float open);
void hatch(Canvas& cv, bool open);
void timer(Canvas& cv, int quarters);
// Under the bread: the lane it goes to, or with `three` (0..1, as they are laid from the left) the lane of each row
void cloth(Canvas& cv, uint32_t lane, const uint32_t lanes[Bench::kBands], float three);

}   // namespace gfx::scenes::bakery
