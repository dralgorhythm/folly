#ifndef __GFX_SCENES_SHAPES_H
#define __GFX_SCENES_SHAPES_H

#include <math.h>

#include "gfx/ArtPixel.h"

// What the scenes share. Their marks are an art pixel (3 px) thick like the backdrops, but placed to the screen pixel, so a slow one glides and a
// knob's every click moves it.
#include "gfx/Cast.h"
#include "gfx/Moves.h"

namespace gfx {
namespace scenes {

using art::kPx;
constexpr float kPi = 3.14159265f;
constexpr float kDb60 = 6.9078f;   // exp(-kDb60) is -60 dB: how every DECAY is given

inline int nearest(float v) { return (int)floorf(v + 0.5f); }
inline float root4(float v) { return sqrtf(sqrtf(v)); }   // a time as a distance: 1 ms and 4 s both to be seen, and a click near the top still a pixel
inline float turns(float ms) { return logf(1.0f + ms * 0.05f); }   // a time as an angle, 0..6: it goes on by as much each click, as the knob does (app/KnobTravel.h)

// How much is left of a fall of `decayMs`, 1..0, as the eye can follow it: a hit of 60 ms is over before the display's second frame, and what it
// lit would only blink. So a short fall is drawn over about a quarter of a second, and a long one as it is.
inline float seenFall(float ageMs, float decayMs) {
    constexpr float kSeenMs = 250.0f;
    return expf(-kDb60 * ageMs / sqrtf(decayMs * decayMs + kSeenMs * kSeenMs));
}
// What a hit lights, 1..0 in even steps over a quarter of a second.
inline float struckFor(float ageMs) { return ageMs < 250.0f ? 1.0f - ageMs * 0.004f : 0.0f; }

// How brightly the lane's hits still light something `at` ms away from where they are made, 0..1. Each comes up over `rise` and sinks by `fall`
// (`held`: does not sink), and the brightest counts: a new hit takes over from the last without a flash or a drop.
float ringing(const Moves& m, float rise, float fall, float at = 0.0f, bool held = false);
// What the hits set swinging, each on top of the last and each from nothing: a swing of 1 at most a hit, `rate` radians a ms, gone after `decayMs`,
// and beginning `at` ms after the hit.
float shaken(const Moves& m, float decayMs, float rate, float at = 0.0f);
// Where a vibrato of `hz` that starts with each hit is now, -1..1; 0 while nothing sounds. It is the mean of the last tenth of a second: a new note's
// start is crossed and not jumped. One too quick to follow by eye lies still instead of flickering: all of it to 5 Hz, none from 9.
float swung(const Moves& m, float hz);
// A slow swing, -1..1, that goes by a clock of milliseconds (Moves::runMs): `period` ms there and back, `phase` in radians.
float swaying(uint32_t ms, uint32_t period, float phase = 0.0f);
// How far a runner is, 0..1, `part` (0..1) of its time gone: off and to a stop over a seventh of the way each, at one pace between.
float strides(float part);
// Up from 0 to 1 and down again, soft at both ends, while `ms` goes from `from` to `to`; 0 outside. What a creature does and then has done.
float bout(uint32_t ms, uint32_t from, uint32_t to);

inline float between(float from, float to, float part) { return from + (to - from) * part; }

// A knob's turn as the scenes feel it: what it moves goes past where it is going and swings back.
struct Turn {
    uint32_t ms;
    TurnWay way;
    bool live() const { return ms < 500; }
    float spring() const { return tiltOf(ms, way); }   // -1..1
};

// A filled round, `rx` by `ry` (at most 216), in columns an art pixel wide. It works them out in gColumns (gfx/WaveScratch.h), as every wide curve
// here does: the stack has no room for them (tools/stack_check.py). So fill one, draw it, and only then start the next.
void round(Canvas& cv, int cx, int cy, float rx, float ry, uint32_t c, int alpha = 255);

// The note going through a filter: a light that runs up its curve from column `first`, again and again, as long as the note is `loud` (0..1), and goes
// out where the curve comes down to `floor`. `ys`: the curve, one for each of the page's columns, and `floor`, in 1/Canvas::kFine px.
struct Passing {
    int from, to;   // the columns it lights
    Passing(int first, uint32_t runMs, float loud);
    bool lights(int x) const { return x >= from && x < to; }
    void draw(Canvas& cv, const int16_t* ys, int floor, uint32_t c) const;
};

// A stick, or a bird, that falls again after a hit (BOUNCE of engines/Exciter.h, 0..1000): how high it is now, of the height it came from, and
// the marks of how high it comes each time, dashes `tall` px apart from the ground up to its first return.
struct Hops {
    float keeps, gapMs;
    explicit Hops(int bounce, float force = 1.0f);
    float lift(float ageMs) const;    // 0..1; 0 where it lands and once it lies still
    float overMs() const;             // when that is
    void marks(Canvas& cv, int x, int y, int tall, uint32_t c) const;
};

float stair(float at, float tall, float hard);   // a height on floors `tall` apart; `hard` 0..1: from a slope to steps

}  // namespace scenes
}  // namespace gfx

#endif
