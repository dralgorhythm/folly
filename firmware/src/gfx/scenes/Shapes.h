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
constexpr float kDb60 = 6.9078f;   // exp(-kDb60) is -60 dB, as every DECAY is given

inline int nearest(float v) { return (int)floorf(v + 0.5f); }
inline float root4(float v) { return sqrtf(sqrtf(v)); }   // a time as a distance: 1 ms and 4 s both show
// a time as an angle, 0..6: even clicks (app/KnobTravel.h)
inline float turns(float ms) { return logf(1.0f + ms * 0.05f); }

// What is left of a fall of `decayMs`, 1..0, over a quarter of a second at least: shorter would blink.
inline float seenFall(float ageMs, float decayMs) {
    constexpr float kSeenMs = 250.0f;
    return expf(-kDb60 * ageMs / sqrtf(decayMs * decayMs + kSeenMs * kSeenMs));
}
inline float struckFor(float ageMs) { return ageMs < 250.0f ? 1.0f - ageMs * 0.004f : 0.0f; }

// How brightly the hits still light something `at` ms away, 0..1: up over `rise` ms, down by `fall` (`held`: never).
// The brightest counts.
float ringing(const Moves& m, float rise, float fall, float at = 0.0f, bool held = false);
// What the hits set swinging, summed: at most 1 a hit, `rate` radians a ms, gone after `decayMs`, from `at` ms after
// it.
float shaken(const Moves& m, float decayMs, float rate, float at = 0.0f);
// A vibrato of `hz` that starts with each hit, -1..1; 0 in silence. The mean of a tenth of a second, so a new note
// doesn't jump. Full to 5 Hz, none from 9.
float swung(const Moves& m, float hz);
// A slow swing, -1..1: `period` ms there and back, `phase` in radians.
float swaying(uint32_t ms, uint32_t period, float phase = 0.0f);
// How far a runner is, 0..1, with `part` (0..1) of its time gone, eased at both ends.
float strides(float part);
// 0 to 1 and back while `ms` goes from `from` to `to`; 0 outside.
float bout(uint32_t ms, uint32_t from, uint32_t to);

inline float between(float from, float to, float part) { return from + (to - from) * part; }

struct Turn {
    uint32_t ms;
    TurnWay way;
    bool live() const { return ms < 500; }
    float spring() const { return tiltOf(ms, way); }   // -1..1
};

// A filled round, `rx` by `ry` (at most 216). Works in gColumns, as every wide curve here: the stack has no room
// (tools/stack_check.py). So fill one and draw it before starting the next. only columns `from`..`to`
void round(Canvas& cv, int cx, int cy, float rx, float ry, uint32_t c, int alpha = 255, int from = 0, int to = kWidth);

// A light that runs up a filter's curve from column `first` while the note is `loud` (0..1), and goes out where it
// falls to `floor`. `ys`: the curve, a column each; both in 1/Canvas::kFine px.
struct Passing {
    int from, to;   // the columns it lights
    Passing(int first, uint32_t runMs, float loud);
    bool lights(int x) const { return x >= from && x < to; }
    void draw(Canvas& cv, const int16_t* ys, int floor, uint32_t c) const;
};

// A bounce after a hit (BOUNCE of engines/Exciter.h, 0..1000): each fall is `keeps` of the one before, in height and in
// time.
struct Hops {
    float keeps, gapMs;
    explicit Hops(int bounce, float force = 1.0f);
    float lift(float ageMs) const;   // 0..1; 0 where it lands and once it lies still
    float overMs() const;
};

float stair(float at, float tall, float hard);   // a height on floors `tall` apart; `hard` 0..1: slope to steps

}   // namespace scenes
}   // namespace gfx

#endif
