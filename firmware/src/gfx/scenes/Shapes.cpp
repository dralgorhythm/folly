#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {

void round(Canvas& cv, int cx, int cy, float rx, float ry, uint32_t c) {
    constexpr int kHalf = 36;
    int16_t lo[2 * kHalf] = {}, hi[2 * kHalf] = {};
    const uint8_t pick[2 * kHalf] = {};
    for (int i = 0; i < kHalf; ++i) {
        const float x = (float)(i / kPx * kPx + kPx / 2) / rx;
        const int h = x < 1.0f ? nearest(ry * sqrtf(1.0f - x * x)) : 0;
        lo[kHalf + i] = lo[kHalf - 1 - i] = (int16_t)(cy - h);
        hi[kHalf + i] = hi[kHalf - 1 - i] = (int16_t)(cy + h);
    }
    cv.columns(cx - kHalf, lo, hi, pick, 2 * kHalf, c, c);
}

}  // namespace scenes
}  // namespace gfx
