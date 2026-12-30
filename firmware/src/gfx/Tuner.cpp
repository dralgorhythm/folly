#include "gfx/Tuner.h"

#include <math.h>

#include <atomic>

#include "audio/Strip.h"
#include "gfx/WaveScratch.h"

namespace gfx {
namespace {
constexpr int kDown = 4, kAll = 960, kRough = kAll / 2;   // samples of the strip to one, and to look at: 87 ms
constexpr int kLoud = 2047;   // the tallest after scaling: a sum of kWindow products stays under 2^31
constexpr int kWindow = 448, kMost = kAll - kWindow - 2;
static_assert(kAll <= (int)(sizeof gColumns.a / sizeof *gColumns.a), "it lies in the pictures' scratch");

// How like itself x is `lag` later: 1, the same
float alike(const int16_t* x, int n, int lag) {
    int32_t both = 0, own = 0, later = 0;
    for (int i = 0; i < n; ++i) {
        both += x[i] * x[i + lag];
        own += x[i] * x[i];
        later += x[i + lag] * x[i + lag];
    }
    const float all = (float)own + (float)later;
    return all > 0.0f ? 2.0f * (float)both / all : 0.0f;
}

float topOf(float a, float b, float c) {   // of a hill through three, from the middle one
    const float d = a - 2.0f * b + c;
    return d < 0.0f ? 0.5f * (a - c) / d : 0.0f;
}

// The strip's last 87 ms, a quarter of its rate, into gColumns. Its peak, 0: too soft, or it moved
int take(const audio::Strip& s) {
    const uint32_t from = s.end() - (uint32_t)(kAll * kDown);
    if (!s.holds(from)) return 0;
    uint32_t at = s.index(from);
    const int16_t* const ring = s.ring();
    const uint32_t size = s.size();
    int16_t* const x = gColumns.a;
    int top = 0, last = 0;
    for (int i = 0; i < kAll; ++i) {
        int sum = 0;
        for (int k = 0; k < kDown; ++k) {
            sum += ring[at];
            if (++at == size) at = 0;
        }
        const int v = (sum + last) / (2 * kDown);
        last = sum;
        x[i] = (int16_t)v;
        if (v > top || -v > top) top = v < 0 ? -v : v;
    }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    constexpr int kSoft = 100;   // -50 dB
    const int loud = (int)((float)top * s.whole(from));
    if (!s.holds(from) || loud < kSoft) return 0;
    for (int i = 0; i < kAll; ++i) x[i] = (int16_t)(x[i] * kLoud / top);
    for (int i = 0; i < kRough; ++i) gColumns.b[i] = (int16_t)((x[2 * i] + x[2 * i + 1]) / 2);
    return loud;
}

// The mains' own hum, which a cable brings: soft, and to the cent where nobody tunes
bool hums(float hz, int top) {
    constexpr int kHum = 1000;   // -30 dB
    constexpr float kMains[] = {50.0f, 60.0f, 100.0f, 120.0f};
    for (const float mains : kMains)
        if (top < kHum && fabsf(hz - mains) < 0.005f * mains) return true;
    return false;
}

// How much of gColumns.a is a sine of this period: its share of the loudness, 0..1, over whole periods. Two notes
// together repeat as a lower one would, but nothing in them sounds as low as that
float share(float period) {
    const float turn = 6.2831853f / period, c = cosf(turn), s = sinf(turn);
    const int n = (int)(floorf((float)kAll / period) * period);
    float re = 0.0f, im = 0.0f, all = 1.0f, x = 1.0f, y = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float a = (float)gColumns.a[i], to = x * c - y * s;
        re += a * x, im += a * y, all += a * a;
        y = x * s + y * c, x = to;
    }
    return 2.0f * (re * re + im * im) / (all * (float)n);
}

// Its period in samples of gColumns.a, 0: not one steady note
float period() {
    constexpr int kFrom = 4, kTo = 200, kLook = 256;   // C6 to B0
    static_assert(kTo + kLook <= kRough, "inside");
    constexpr float kLike = 0.9f, kFirst = 0.93f, kLeast = 0.002f;
    constexpr float kOne = 32000.0f;
    const int16_t* const x = gColumns.b;
    int16_t* const r = gColumns.b + kRough;   // how alike, a lag each
    static_assert(kRough + kTo < (int)(sizeof gColumns.b / sizeof *gColumns.b), "behind it");
    int32_t own = 0;
    for (int i = 0; i < kLook; ++i) own += x[i] * x[i];
    int32_t later = own;
    for (int k = 1; k <= kTo; ++k) {
        later += x[k + kLook - 1] * x[k + kLook - 1] - x[k - 1] * x[k - 1];
        int32_t both = 0;
        if (k >= kFrom)
            for (int i = 0; i < kLook; ++i) both += x[i] * x[i + k];
        r[k] = (int16_t)(2.0f * kOne * (float)both / ((float)own + (float)later + 1.0f));
    }
    const auto hill = [&](int k) {   // its height, 0: none
        const float a = (float)r[k - 1], b = (float)r[k], c = (float)r[k + 1];
        return b > a && b >= c ? b + 0.25f * topOf(a, b, c) * (c - a) : 0.0f;
    };
    float best = 0.0f;
    for (int k = kFrom + 1; k < kTo; ++k) best = fmaxf(best, hill(k));
    if (best < kLike * kOne) return 0.0f;
    int k = kFrom + 1;
    while (hill(k) < kFirst * best) ++k;
    float p = 2.0f * (float)k;
    // the more periods on, the finer
    for (int m = 1, tries = 0; tries < 12; ++tries) {
        const int most = (int)((float)kMost / p);
        if (m > most) m = most;
        const int lag = (int)(p * (float)m + 0.5f);
        const float a = alike(gColumns.a, kWindow, lag - 1), b = alike(gColumns.a, kWindow, lag),
                    c = alike(gColumns.a, kWindow, lag + 1);
        const bool on = b >= a && b >= c;
        p = ((float)lag + (on ? topOf(a, b, c) : c > a ? 1.0f : -1.0f)) / (float)m;
        if (!on) continue;
        if (b < kLike) return 0.0f;
        if (m == most) return share(p) > kLeast ? p : 0.0f;
        m *= 2;
    }
    return 0.0f;
}
}   // namespace

void Tuner::look(const audio::Strip* strip, uint32_t ms) {
    if (ms - listened_ >= kEachMs) listened_ = ms, listen(strip, ms);
    const float to = (float)(shows_ ? cents_ : kRests), left = to - needle_;
    needle_ = fabsf(left) < 0.5f ? to : to - left * expf(-fminf((float)(ms - was_), 1000.0f) * (1.0f / 70.0f));
    was_ = ms;
}

void Tuner::listen(const audio::Strip* strip, uint32_t ms) {
    const int top = strip ? take(*strip) : 0;
    const float p = top ? period() : 0.0f, hz = p > 0.0f ? (float)strip->rate() / ((float)kDown * p) : 0.0f;
    if (hz > 0.0f && !hums(hz, top)) {
        const float now = 69.0f + 12.0f * log2f(hz / 440.0f);
        const bool same = agreed_ && fabsf(now - at_) < 0.4f;
        agreed_ = !same ? 1 : agreed_ < 8 ? (uint8_t)(agreed_ + 1) : agreed_;
        at_ += (now - at_) / (float)agreed_;
        heardAt_ = ms;
        if (agreed_ < 4) return;
        // a note holds on a little past the middle to the next, and a number until it is wrong by most of one
        if (!shows_ || fabsf(at_ - (float)note_) > 0.53f) note_ = (uint8_t)(at_ + 0.5f), cents_ = 127;
        const float off = fmaxf(-50.0f, fminf(50.0f, (at_ - (float)note_) * 100.0f));
        if (fabsf(off - (float)cents_) > 0.8f) cents_ = (int8_t)lrintf(off);
        shows_ = true;
    } else if (ms - heardAt_ > kLetsGoMs) agreed_ = 0, shows_ = false;
}

}   // namespace gfx
