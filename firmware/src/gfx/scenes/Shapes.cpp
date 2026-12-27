#include "gfx/scenes/Shapes.h"

#include "engines/Exciter.h"
#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {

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
float swung(const Moves& m, float hz) {
    constexpr int kLooks = 8, kEach = 13;
    if (m.heard <= 0.0f || hz >= 9.0f) return 0.0f;
    float sum = 0.0f;
    for (uint32_t ago = 0; ago < kLooks * kEach; ago += kEach) {
        const uint32_t since = m.past[0] >= ago ? m.past[0] - ago : m.past[1] - ago;   // (before the last note it was the one before's)
        const float c = (float)(since % 3600000u) * hz * 0.001f;
        sum += sinf(2.0f * kPi * (c - floorf(c)));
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

void round(Canvas& cv, int cx, int cy, float rx, float ry, uint32_t c, int alpha) {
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
    cv.columns(cx - half, lo, hi, pick, 2 * half, c, c, 1, alpha);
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
    if (b - a >= kPx) cv.line(a, ys + a, b - a, 5, c);
}

Hops::Hops(int bounce, float force) {
    const engines::exciter::Falls f = engines::exciter::fallsOf((float)bounce * 0.001f, force);
    keeps = f.keeps;
    gapMs = f.gapMs;
}
float Hops::lift(float ageMs) const {
    float gap = gapMs, high = keeps;
    while (high > engines::exciter::kHopLeast && gap > engines::exciter::kGapLeastMs) {
        if (ageMs < gap) { const float u = ageMs / gap; return 4.0f * u * (1.0f - u) * high; }
        ageMs -= gap; gap *= keeps; high *= keeps;
    }
    return 0.0f;
}
float Hops::overMs() const {
    float gap = gapMs, high = keeps, all = 0.0f;
    while (high > engines::exciter::kHopLeast && gap > engines::exciter::kGapLeastMs) { all += gap; gap *= keeps; high *= keeps; }
    return all;
}
void Hops::marks(Canvas& cv, int x, int y, int tall, uint32_t c) const {
    constexpr int kMarks = 5;
    float high = keeps;
    for (int i = 0; i < kMarks && (high > 0.1f || (i == 0 && high > 0.0f)); ++i, high *= keeps) {
        const int w = 3 + nearest(51.0f * high);
        cv.fill(x - w, y - nearest((float)tall * high), w, kPx, c, nearest(110.0f + 145.0f * high));
    }
}

float stair(float at, float tall, float hard) {
    const float n = at / tall, k = floorf(n), edge = 0.5f + (n - k - 0.5f) * (1.0f + 11.0f * hard);   // the edge is half way between two floors
    return tall * (k + (edge < 0.0f ? 0.0f : edge > 1.0f ? 1.0f : edge));
}

}  // namespace scenes
}  // namespace gfx
