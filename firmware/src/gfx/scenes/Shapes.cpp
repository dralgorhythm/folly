#include "gfx/scenes/Shapes.h"

#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {

float Turn::spring() const { return live() ? (float)way * expf(-0.009f * (float)ms) * cosf(0.024f * (float)ms) : 0.0f; }

void round(Canvas& cv, int cx, int cy, float rx, float ry, uint32_t c) {
    constexpr int kHalf = 216;
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    static const uint8_t pick[2 * kHalf] = {};
    const int wide = (nearest(rx) + kPx) / kPx * kPx, half = wide < kHalf ? wide : kHalf;
    for (int i = 0; i < half; ++i) {
        const float x = (float)(i / kPx * kPx + kPx / 2) / rx;
        const int h = x < 1.0f ? nearest(ry * sqrtf(1.0f - x * x)) : 0;
        lo[half + i] = lo[half - 1 - i] = (int16_t)(cy - h);
        hi[half + i] = hi[half - 1 - i] = (int16_t)(cy + h);
    }
    cv.columns(cx - half, lo, hi, pick, 2 * half, c, c);
}

Passing::Passing(int first, uint32_t ageMs, float loud) {
    constexpr int kSweepMs = 600, kLongest = 72;   // half its length; as fast as the light on PRISM's OSC page
    const int half = nearest(loud * (float)kLongest), at = first + (int)(ageMs % kSweepMs) * (kWidth + kLongest - first) / kSweepMs;
    from = at - half < first ? first : at - half;
    to = at + half > kWidth ? kWidth : at + half;
}
void Passing::draw(Canvas& cv, const int16_t* ys, int floor, uint32_t c) const {
    int a = from, b = to;
    while (b > a && ys[b - 1] >= floor) --b;
    while (a < b && ys[a] >= floor) ++a;
    if (b - a >= kPx) cv.curve(a, ys + a, b - a, 7, c);
}

}  // namespace scenes
}  // namespace gfx
