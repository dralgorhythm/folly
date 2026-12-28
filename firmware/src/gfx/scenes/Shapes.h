#ifndef __GFX_SCENES_SHAPES_H
#define __GFX_SCENES_SHAPES_H

#include <math.h>

#include "gfx/ArtPixel.h"

// Marks are an art pixel (3 px) thick, but placed to the screen pixel, so slow ones glide.
#include "gfx/Cast.h"
#include "gfx/Moves.h"

namespace gfx {
namespace scenes {

using art::kPx;
constexpr float kPi = 3.14159265f;
constexpr float kDb60 = 6.9078f;   // exp(-kDb60) is -60 dB

inline int nearest(float v) { return (int)floorf(v + 0.5f); }
inline float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
inline float soft(float v) {
    v = unit(v);
    return v * v * (3.0f - 2.0f * v);
}
inline float root4(float v) { return sqrtf(sqrtf(v)); }
// a time as an angle, 0..6: even clicks (app/KnobTravel.h)
inline float turns(float ms) { return logf(1.0f + ms * 0.05f); }

// What is left of a fall of `decayMs`, 1..0, over at least a quarter of a second.
inline float seenFall(float ageMs, float decayMs) {
    constexpr float kSeenMs = 250.0f;
    return expf(-kDb60 * ageMs / sqrtf(decayMs * decayMs + kSeenMs * kSeenMs));
}
inline float struckFor(float ageMs) { return ageMs < 250.0f ? 1.0f - ageMs * 0.004f : 0.0f; }

// How brightly the hits still light something `at` ms away, 0..1: up over `rise` ms, down by `fall` (`held`: never).
float ringing(const Moves& m, float rise, float fall, float at = 0.0f, bool held = false);
// What the hits set swinging, summed: at most 1 a hit, `rate` radians a ms, gone after `decayMs`, from `at` ms on.
float shaken(const Moves& m, float decayMs, float rate, float at = 0.0f);
// A vibrato of `hz` that starts with each hit, -1..1; 0 in silence. Averaged, so a new note doesn't jump; fades out
// from 5 to 9 Hz.
float swung(const Moves& m, float hz);
// -1..1; `period` in ms, `phase` in radians
float swaying(uint32_t ms, uint32_t period, float phase = 0.0f);
// How far a runner is, 0..1, with `part` (0..1) of its time gone, eased at both ends.
float strides(float part);
float bout(uint32_t ms, uint32_t from, uint32_t to);

inline float between(float from, float to, float part) { return from + (to - from) * part; }

struct Turn {
    uint32_t ms;
    TurnWay way;
    bool live() const { return ms < 500; }
    float spring() const { return tiltOf(ms, way); }   // -1..1
};

// A filled ellipse, `rx` (at most 216) by `ry`, only its columns `from`..`to`. Works in gColumns, as every wide curve
// here, for the stack has no room (tools/stack_check.py): fill one and draw it before starting the next.
void round(Canvas& cv, int cx, int cy, float rx, float ry, uint32_t c, int alpha = 255, int from = 0, int to = kWidth);

// A light that runs up a filter's curve from column `first` while the note is `loud` (0..1), and goes out where it
// falls to `floor`. `ys`: the curve; both in 1/Canvas::kFine px.
struct Passing {
    int from, to;
    Passing(int first, uint32_t runMs, float loud);
    bool lights(int x) const { return x >= from && x < to; }
    void draw(Canvas& cv, const int16_t* ys, int floor, uint32_t c) const;
};

// The bounces after a hit (BOUNCE of engines/Exciter.h, 0..1000): each is `keeps` of the one before, in height and
// time.
struct Hops {
    float keeps, gapMs;
    explicit Hops(int bounce, float force = 1.0f);
    float lift(float ageMs) const;
    float overMs() const;
};

float stair(float at, float tall, float hard);   // a height on floors `tall` apart; `hard` 0..1: slope to steps

}   // namespace scenes
}   // namespace gfx

#endif
