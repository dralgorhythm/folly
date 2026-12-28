#include "gfx/Spectrum.h"

#include <math.h>
#include <string.h>

#include "gfx/WaveScratch.h"

namespace gfx {
namespace spectrum {
namespace {

constexpr int kHalf = kSamples / 2, kQuarter = kSamples / 4;
constexpr double kTurn = 6.283185307179586;

// Half a turn of a sine in 16 bits, a whole turn being kSamples steps, out of two tables: the quarter turn written out
// is a KB of flash.
constexpr int kFine = 16, kCoarse = kQuarter / kFine;
struct Sines {
    // 32767 with 15 bits below the point; 1 with 30
    int32_t coarse[kCoarse + 1] = {}, fine[kFine] = {}, fineCos[kFine] = {};
    static constexpr double exact(int step) {
        const double x = kTurn * step / kSamples;
        double term = x, sum = x;
        // the series, past 16 bits
        for (int k = 1; k < 9; ++k) {
            term *= -x * x / ((2 * k) * (2 * k + 1));
            sum += term;
        }
        return sum;
    }
    constexpr Sines() {
        for (int i = 0; i <= kCoarse; ++i) coarse[i] = (int32_t)(exact(i * kFine) * 32767.0 * (1 << 15) + 0.5);
        for (int i = 0; i < kFine; ++i) {
            fine[i] = (int32_t)(exact(i) * (1 << 30) + 0.5);
            fineCos[i] = (int32_t)(exact(kQuarter - i) * (1 << 30) + 0.5);
        }
    }
    constexpr int at(int i) const {   // i: 0..kQuarter
        const int a = i / kFine, b = i % kFine;
        return (int)(((int64_t)coarse[a] * fineCos[b] + (int64_t)coarse[kCoarse - a] * fine[b] + (int64_t(1) << 44)) >>
                     45);
    }
    constexpr bool good() const {
        for (int i = 0; i <= kQuarter; ++i)
            if (at(i) != (int)(exact(i) * 32767.0 + 0.5)) return false;
        return true;
    }
};
constexpr Sines kSines;
static_assert(kSines.good(), "every step as the whole table had it");

int sine(int i) { return kSines.at(i <= kQuarter ? i : kHalf - i); }   // i: 0..kHalf, half a turn
int cosine(int i) { return i <= kQuarter ? kSines.at(kQuarter - i) : -kSines.at(i - kQuarter); }

int size(int v) { return v < 0 ? -v : v; }

struct Pair {
    int16_t re, im;
};
static_assert(sizeof gColumns >= sizeof(Pair) * kHalf, "the transform fits the pages' scratch");

// In place, scaled down only as far as each pass needs. Returns how many halvings it took.
int transform(Pair* z, int peak) {
    for (int i = 1, j = 0; i < kHalf; ++i) {
        int bit = kHalf >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            const Pair t = z[i];
            z[i] = z[j];
            z[j] = t;
        }
    }
    int halved = 0;
    for (int len = 1; len < kHalf; len <<= 1) {
        constexpr int kGrows = 13500;   // a pass makes a value up to 2.42 times as large
        const int down = peak > 2 * kGrows ? 2 : peak > kGrows ? 1 : 0;
        halved += down;
        peak = 0;
        const int step = kHalf / len;
        for (int k = 0; k < len; ++k) {
            const int c = cosine(k * step), s = -sine(k * step);
            for (int a = k; a < kHalf; a += 2 * len) {
                Pair &p = z[a], &q = z[a + len];
                const int re = (q.re * c - q.im * s) >> 15, im = (q.re * s + q.im * c) >> 15, pr = p.re, pi = p.im;
                p.re = (int16_t)((pr + re) >> down);
                p.im = (int16_t)((pi + im) >> down);
                q.re = (int16_t)((pr - re) >> down);
                q.im = (int16_t)((pi - im) >> down);
                // never less than the largest, and at most twice it
                peak |= size(p.re) | size(p.im) | size(q.re) | size(q.im);
            }
        }
    }
    return halved;
}

// 1..kHalf - 1, out of the pairs its samples were packed into.
float powerAt(const Pair* z, int k) {
    const Pair a = z[k], b = z[kHalf - k];
    const float er = 0.5f * (float)(a.re + b.re), ei = 0.5f * (float)(a.im - b.im), qr = 0.5f * (float)(a.im + b.im),
                qi = 0.5f * (float)(b.re - a.re);
    const float c = (float)cosine(k) / 32767.0f, s = -(float)sine(k) / 32767.0f;
    const float re = er + qr * c - qi * s, im = ei + qr * s + qi * c;
    return re * re + im * im;
}

}   // namespace

float pitchAt(float i) { return kFrom * exp2f(i * (1.0f / (float)(kPitches - 1)) * 8.6179f); }   // log2(kTo / kFrom)

float decibels(float power) {
    if (power < 1e-12f) return -120.0f;
    uint32_t bits;
    memcpy(&bits, &power, sizeof bits);
    const int e = (int)(bits >> 23) - 127;
    bits = (bits & 0x7fffffu) | 0x3f800000u;
    float m;
    memcpy(&m, &bits, sizeof m);
    return 3.0103f * ((float)e + (-0.33582878f * m + 2.0f) * m - 1.65871022f);   // log2 over 1..2, off by 0.009 at most
}

void of(const int16_t* ring, int head, uint8_t out[kPitches]) {
    int peak = 0;
    for (int i = 0; i < kSamples; ++i) peak |= size(ring[i]);
    if (peak < 4) {
        memset(out, 0, kPitches);
        return;
    }
    int up = 0;
    while (peak << up < 8192) ++up;   // quiet sounds keep their bits
    Pair* const z = reinterpret_cast<Pair*>(&gColumns);
    int most = 0;
    for (int i = 0; i < kSamples; i += 2) {   // one step of the window for two samples
        // in softly over the first half, out at once: what just sounded counts most
        const int w = sine(i / 2), square = (w * w) >> 15;
        const auto heard = [&](int at) {
            const int ramp = at < kHalf ? 6554 + 26213 * at / kHalf : 32767;
            const int v =
                (int)(((int64_t)(ring[(head + at) & (kSamples - 1)] * (1 << up)) * square >> 15) * ramp >> 15);
            most |= size(v / 2);
            return (int16_t)(v / 2);
        };
        z[i / 2] = {heard(i), heard(i + 1)};
    }
    const int halved = transform(z, most);
    // full scale: a sine of 32768 comes out as kSamples / 4 times it, by the window
    const float scale = 2.0f * (float)(1 << halved) / ((float)(1 << up) * 32768.0f * (float)(kSamples / 4)),
                power = scale * scale;
    constexpr float kStep = kRate / (float)kSamples;
    const float half = pitchAt(0.5f) / kFrom;
    float at = kFrom / kStep, edge = at / half;
    for (int i = 0; i < kPitches; ++i, at *= half * half) {
        const float next = at * half;
        int lo = (int)ceilf(edge), hi = (int)ceilf(next);
        hi = hi < kHalf ? hi : kHalf;
        float p = 0.0f;
        if (hi - lo > 1) {   // several steps under one pitch: the loudest
            for (int k = lo; k < hi; ++k)
                if (const float q = powerAt(z, k); q > p) p = q;
        } else {   // the lows: between two steps
            const int k = at < 1.0f ? 1 : (int)at < kHalf - 2 ? (int)at : kHalf - 2;
            const float u = at - (float)k, a = sqrtf(powerAt(z, k)), b = sqrtf(powerAt(z, k + 1)),
                        m = a + (b - a) * (u < 0.0f ? 0.0f : u);
            p = m * m;
        }
        edge = next;
        float lean = 3.2f * (float)i * (8.6179f / (float)(kPitches - 1)) - 5.88f;
        lean = lean < -3.2f ? -3.2f : lean > 19.2f ? 19.2f : lean;
        float db = 2.0f * (decibels(p * power) + lean - kFloorDb);
        db = db < 0.0f ? 0.0f : db > 255.0f ? 255.0f : db;
        out[i] = (uint8_t)(db + 0.5f);
    }
    constexpr int kSlope = 7;   // 3.5 dB a pitch
    for (int i = 1; i < kPitches; ++i)
        if (out[i] + kSlope < out[i - 1]) out[i] = (uint8_t)(out[i - 1] - kSlope);
    for (int i = kPitches - 1; i--;)
        if (out[i] + kSlope < out[i + 1]) out[i] = (uint8_t)(out[i + 1] - kSlope);
}

}   // namespace spectrum
}   // namespace gfx
