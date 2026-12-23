#include "gfx/scenes/Shapes.h"

#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {

float Turn::spring() const { return live() ? (float)way * expf(-0.009f * (float)ms) * cosf(0.024f * (float)ms) : 0.0f; }

float ringing(const Moves& m, float rise, float fall, float at, bool held) {
    float most = 0.0f;
    for (const uint32_t ago : m.past) {
        const float since = (float)ago - at, here = since < 0.0f ? 0.0f : since < rise ? since / rise : held ? 1.0f : expf((rise - since) / fall);
        if (here > most) most = here;
    }
    return most;
}
float shaken(const Moves& m, float decayMs, float rate, float at) {
    float sum = 0.0f;
    for (const uint32_t ago : m.past) if (const float t = (float)ago - at; t > 0.0f) sum += seenFall(t, decayMs) * sinf(t * rate);
    return sum;
}
float lfoWave(Lfo shape, float c) {
    const float p = c - floorf(c);
    switch (shape) {
        case Lfo::Tri: { const float q = p < 0.75f ? p : p - 1.0f; return 1.0f - 4.0f * fabsf(q - 0.25f); }
        case Lfo::Square: return p < 0.5f ? 1.0f : -1.0f;
        case Lfo::Saw: return 2.0f * p - 1.0f;
        case Lfo::Hold: { uint32_t n = (uint32_t)(int)floorf(c) * 2654435761u; n ^= n >> 15; return (float)(n & 1023u) / 511.5f - 1.0f; }
        default: return sinf(2.0f * kPi * p);
    }
}
float swung(const Moves& m, Lfo shape, float hz, const uint32_t* clockMs) {
    constexpr int kLooks = 8;
    if (m.heard <= 0.0f || hz >= 9.0f) return 0.0f;
    const uint32_t each = shape == Lfo::Sine || shape == Lfo::Tri ? 13 : 26;
    float sum = 0.0f;
    for (uint32_t ago = 0; ago < kLooks * each; ago += each) {
        const uint32_t since = clockMs ? *clockMs - ago : m.past[0] >= ago ? m.past[0] - ago : m.past[1] - ago;   // (before the last note it was the one before's)
        sum += lfoWave(shape, (float)(since % 3600000u) * hz * 0.001f);
    }
    return m.heard * (hz > 5.0f ? (9.0f - hz) / 4.0f : 1.0f) * sum / (float)kLooks;
}
float swaying(uint32_t ms, uint32_t period, float phase) { return sinf(2.0f * kPi * (float)(ms % period) / (float)period + phase); }
float strides(float part) {
    constexpr float kEase = 0.14f, kPace = 1.0f / (1.0f - kEase);
    if (part >= 1.0f) return 1.0f;
    if (part < kEase) return 0.5f * kPace * part * part / kEase;
    if (part > 1.0f - kEase) return 1.0f - 0.5f * kPace * (1.0f - part) * (1.0f - part) / kEase;
    return kPace * (part - 0.5f * kEase);
}
float bout(uint32_t ms, uint32_t from, uint32_t to) {
    if (ms <= from || ms >= to) return 0.0f;
    const float s = sinf(kPi * (float)(ms - from) / (float)(to - from));
    return s * s;
}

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

Passing::Passing(int first, uint32_t runMs, float loud) {
    constexpr int kSweepMs = 2200, kLongest = 72;   // half its length
    const float swells = 4.0f * bout(runMs % kSweepMs, 0, kSweepMs);   // it comes up at the start of its way and goes out at the end
    const int half = nearest(loud * (swells < 1.0f ? swells : 1.0f) * (float)kLongest), at = first - kLongest + (int)(runMs % kSweepMs) * (kWidth + 2 * kLongest - first) / kSweepMs;
    from = at - half < first ? first : at - half;
    to = at + half > kWidth ? kWidth : at + half;
}
void Passing::draw(Canvas& cv, const int16_t* ys, int floor, uint32_t c) const {
    int a = from, b = to;
    while (b > a && ys[b - 1] >= floor) --b;
    while (a < b && ys[a] >= floor) ++a;
    if (b - a >= kPx) cv.curve(a, ys + a, b - a, 7, c);
}

float stair(float at, float tall, float hard) {
    const float n = at / tall, k = floorf(n), edge = 0.5f + (n - k - 0.5f) * (1.0f + 11.0f * hard);   // the edge is half way between two floors
    return tall * (k + (edge < 0.0f ? 0.0f : edge > 1.0f ? 1.0f : edge));
}

}  // namespace scenes
}  // namespace gfx
