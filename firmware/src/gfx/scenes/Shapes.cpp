#include "gfx/scenes/Shapes.h"

#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {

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

}  // namespace scenes
}  // namespace gfx
