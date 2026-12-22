#ifndef __GFX_SCENES_SHAPES_H
#define __GFX_SCENES_SHAPES_H

#include <math.h>

#include "gfx/ArtPixel.h"

// What the scenes share. Their marks are an art pixel (3 px) thick like the backdrops, but placed to the screen pixel, so a slow one glides and a
// knob's every click moves it.
#include "gfx/Cast.h"

namespace gfx {
namespace scenes {

using art::kPx;
constexpr float kPi = 3.14159265f;
constexpr float kDb60 = 6.9078f;   // exp(-kDb60) is -60 dB: how every DECAY is given

inline int nearest(float v) { return (int)floorf(v + 0.5f); }
inline float root4(float v) { return sqrtf(sqrtf(v)); }   // a time as a distance: 1 ms and 4 s both to be seen, and a click near the top still a pixel
inline float turns(float ms) { return log1pf(ms * 0.05f); }   // a time as an angle, 0..6: it goes on by as much each click, as the knob does (app/KnobTravel.h)

// How much is left of a fall of `decayMs`, 1..0, as the eye can follow it: a hit of 60 ms is over before the display's second frame, and what it
// lit would only blink. So a short fall is drawn over about a quarter of a second, and a long one as it is.
inline float seenFall(float ageMs, float decayMs) {
    constexpr float kSeenMs = 250.0f;
    return expf(-kDb60 * ageMs / sqrtf(decayMs * decayMs + kSeenMs * kSeenMs));
}
// What a hit lights, 1..0 in even steps over a quarter of a second.
inline float struckFor(float ageMs) { return ageMs < 250.0f ? 1.0f - ageMs * 0.004f : 0.0f; }

// A knob's turn as the scenes feel it: what it moves leaps past where it is going and swings back.
struct Turn {
    uint32_t ms;
    int way;
    bool live() const { return ms < 500; }
    float spring() const { return live() ? (float)way * expf(-0.009f * (float)ms) * cosf(0.024f * (float)ms) : 0.0f; }   // -1..1, over in half a second
};

// A filled round, `rx` by `ry` (at most 216), in columns an art pixel wide. It works them out in gColumns (gfx/WaveScratch.h), as every wide curve
// here does: the stack has no room for them (tools/stack_check.py). So fill one, draw it, and only then start the next.
void round(Canvas& cv, int cx, int cy, float rx, float ry, uint32_t c);

// The note going through a filter: a light that runs up its curve from column `first` while the note sounds, as long as it is `loud` (0..1), and goes
// out where the curve comes down to `floor`. `ys`: the curve, a row for each of the page's columns.
struct Passing {
    int from, to;   // the columns it lights
    Passing(int first, uint32_t ageMs, float loud);
    bool lights(int x) const { return x >= from && x < to; }
    void draw(Canvas& cv, const int16_t* ys, int floor, uint32_t c) const;
};

}  // namespace scenes
}  // namespace gfx

#endif
