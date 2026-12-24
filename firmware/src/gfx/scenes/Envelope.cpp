#include "gfx/scenes/Envelope.h"

#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {

float Envelope::at(float ageMs) const {
    if (ageMs < (float)attack) return ageMs / (float)attack;
    const float s = (float)sustain * 0.001f;
    return s + (1.0f - s) * expf(-kDb60 * (ageMs - (float)attack) / (float)decay);
}

EnvelopeLine::EnvelopeLine(const Envelope& e, int x0, int top, int foot, float scale, int hold) : ms{(float)e.attack, (float)e.decay, (float)e.release} {
    x[0] = x0;
    x[1] = x[0] + 9 + nearest(scale * root4(ms[0]));
    x[2] = x[1] + 12 + nearest(scale * root4(ms[1]));
    x[3] = x[2] + hold + nearest((float)(e.sustain * hold) * 0.001f);
    x[4] = x[3] + 12 + nearest(scale * root4(ms[2]));
    y[0] = y[4] = foot;
    y[1] = top;
    y[2] = y[3] = foot - nearest((float)(e.sustain * (foot - top - 6)) * 0.001f);
}

int EnvelopeLine::rowAt(int col) const {
    const auto slope = [col](int a, int b, int from, int to) {   // round at the top and at the foot, as old hills are
        const float u = (float)(col - a) / (float)(b - a);
        return from + nearest((float)(to - from) * u * u * (3.0f - 2.0f * u));
    };
    return col < x[1] ? slope(x[0] - kSkirt, x[1], y[0], y[1]) : col < x[2] ? slope(x[1], x[2], y[1], y[2]) : col < x[3] ? y[2] : slope(x[3], x[4], y[3], y[4]);
}

void EnvelopeLine::draw(Canvas& cv, uint32_t lit, uint32_t body, uint32_t shade) const {
    int16_t *const top = gColumns.a, *const foot = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    const int from = x[0] - kSkirt, n = (x[4] - from) / kPx, peak = (x[1] - from) / kPx;
    static constexpr int8_t kRough[] = {0, 1, 0, 0, 1, 1, 0, 2, 1, 0, 0, 1, 2, 1, 0, 1};   // art px, the same rock every time
    const auto rock = [&](int i) { const int r = rowAt(from + i * kPx) + (i < peak - 1 || i > peak + 2 ? kRough[(from / kPx + i) & 15] * kPx : 0); return r < y[0] ? r : y[0]; };
    for (int i = 0; i < n; ++i) { top[i] = (int16_t)rock(i); foot[i] = (int16_t)y[0]; pick[i] = 0; }
    cv.columns(from, top, foot, pick, n, body, body, kPx);
    // the side away from the light: from the peak down, its edge in folds
    constexpr int kFold = 8;   // columns it reaches back under the peak
    const int first = peak > kFold ? peak - kFold : 0;
    for (int i = first; i < n; ++i) {
        const int back = peak - i, under = back > 0 ? y[1] + back * (y[0] - y[1]) / kFold + (i & 1) * 3 * kPx : 0, r = rock(i);
        top[i - first] = (int16_t)(under > y[0] ? y[0] : under > r ? under : r);
        foot[i - first] = (int16_t)y[0];
    }
    if (n > first) cv.columns(from + first * kPx, top, foot, pick, n - first, shade, shade, kPx);
    // SUSTAIN is level ground the light lies on: only the slopes before and after it are in shade, their edges in the same folds
    const int a = (x[2] - from) / kPx, b = (x[3] - from) / kPx, level = y[0] - y[2];
    if (level > 2 * kPx && b > a) {
        const int start = a - kFold > peak ? a - kFold : peak + 1, wide = b - start;
        const auto fold = [&](int back) { return back * level / kFold + (back & 1) * 3 * kPx; };
        for (int i = 0; i < wide; ++i) {
            const int at = start + i, r = rock(at), from2 = at < a ? r + fold(a - at) : r, to = b - at < kFold ? y[2] + fold(b - at) : y[0];
            top[i] = (int16_t)(from2 < y[0] ? from2 : y[0]);
            foot[i] = (int16_t)(to > y[0] ? y[0] : to > top[i] ? to : top[i]);
        }
        if (wide > 0) cv.columns(from + start * kPx, top, foot, pick, wide, body, body, kPx);
        for (int i = a; i < b; ++i) { top[i - a] = (int16_t)rock(i); foot[i - a] = (int16_t)(top[i - a] + (1 + (i & 1)) * kPx); }
        cv.columns(from + a * kPx, top, foot, pick, b - a, lit, lit, kPx);
    }
    // and the light, along the other
    for (int i = 0; i <= peak && i < n; ++i) { const int r = rock(i), end = r + (i + 3 > peak ? 4 : 1 + (i & 1)) * kPx; top[i] = (int16_t)r; foot[i] = (int16_t)(end < y[0] ? end : y[0]); }
    cv.columns(from, top, foot, pick, peak < n ? peak + 1 : n, lit, lit, kPx);
}

}  // namespace scenes
}  // namespace gfx
