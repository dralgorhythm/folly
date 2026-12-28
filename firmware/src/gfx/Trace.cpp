#include "gfx/Trace.h"

#include <math.h>
#include <string.h>

#include "gfx/Spectrum.h"
#include "gfx/WaveScratch.h"

namespace gfx {
namespace {

constexpr int kN = spectrum::kSamples;
constexpr float kPerMs = spectrum::kRate * 0.001f, kPicture = 33.0f, kUnit = 16000.0f;   // kUnit: 1.0 of a stored shape

struct Sound {   // from the oldest sample to the newest
    const int16_t* ring;
    int head;
    float operator[](int i) const { return (float)ring[(head + i) & (kN - 1)] * (1.0f / 32768.0f); }
    float between(float at) const {
        const int i = (int)at;
        return (*this)[i] + ((*this)[i + 1] - (*this)[i]) * (at - (float)i);
    }
    float peak(int from, int to) const {
        float p = 0.0f;
        for (int i = from; i < to; ++i) p = fmaxf(p, fabsf((*this)[i]));
        return p;
    }
};

// One cycle, in samples, by how like itself the sound is a little later, at a quarter of its rate; 0: nothing in it
// repeats.
float periodOf(const Sound& s) {
    constexpr int kDown = 4, kAll = kN / kDown, kShort = 4, kLong = 170, kSum = kAll - kLong;
    int16_t* const y = gColumns.a;
    int16_t* const like = gColumns.b;   // in thousandths
    static_assert(sizeof gColumns.a >= kAll * sizeof(int16_t), "it fits the pages' scratch");
    int all = 0;
    for (int i = 0; i < kAll; ++i) {
        int v = 0;
        for (int k = 0; k < kDown; ++k) v += s.ring[(s.head + kDown * i + k) & (kN - 1)];
        y[i] = (int16_t)(v / kDown);
        all += y[i];
    }
    const int mean = all / kAll;
    int most = 1;
    for (int i = 0; i < kAll; ++i) most |= y[i] - mean < 0 ? mean - y[i] : y[i] - mean;
    int down = 0;
    while (most >> down > 2047) ++down;   // so that a sum of kSum products fits a word
    for (int i = 0; i < kAll; ++i) y[i] = (int16_t)((y[i] - mean) >> down);
    // The later stretch stays, the earlier one goes back a place a time.
    const int16_t* const later = y + (kAll - kSum);
    int bb = 1, aa = 1;
    for (int i = 0; i < kSum; ++i) bb += later[i] * later[i], aa += later[i - kShort] * later[i - kShort];
    float best = 0.0f;
    bool dipped = false;
    for (int lag = kShort; lag < kLong; ++lag) {
        const int16_t* const early = later - lag;
        int ab = 0;
        for (int i = 0; i < kSum; ++i) ab += early[i] * later[i];
        like[lag] = (int16_t)(1000.0f * (float)ab / sqrtf((float)aa * (float)bb));
        dipped = dipped || like[lag] < 200;
        if (dipped) best = fmaxf(best, (float)like[lag]);
        if (lag + 1 < kLong) aa += early[-1] * early[-1] - early[kSum - 1] * early[kSum - 1];
    }
    if (best < 300.0f) return 0.0f;
    dipped = false;
    for (int lag = kShort; lag < kLong - 1; ++lag) {   // the first that is nearly as like as the likest
        dipped = dipped || like[lag] < 200;
        if (dipped && (float)like[lag] > 0.86f * best && like[lag] >= like[lag + 1]) return (float)(kDown * lag);
    }
    return 0.0f;
}

// ... of a sound too high or too rough for that: by how often it crosses the middle.
float periodByCrossings(const Sound& s) {
    constexpr int kOver = 700, kFew = 20, kMany = 170;
    int n = 0;
    for (int i = kN - kOver; i < kN; ++i) n += (s[i] > 0.0f) != (s[i - 1] > 0.0f);
    // under 0: only if nothing repeats
    return n > kMany ? 2.0f * kOver / (float)n : n > kFew ? -2.0f * kOver / (float)n : 0.0f;
}

}   // namespace

float eased(float dtMs, float tauMs) { return 1.0f - expf(-dtMs / tauMs); }

void Trace::begin() {
    memset(shape_, 0, sizeof shape_);
    memset(goal_, 0, sizeof goal_);
    memset(look_, 0, sizeof look_);
    period_ = 200.0f;
    window_ = 600.0f;
    top_ = 0.02f;
    tall_ = bright_ = 0.0f;
    way_ = 1.0f;
    heldMs_ = 0.0f;
    waitMs_ = 100.0f;
    has_ = struck_ = false;
}

void Trace::other() {
    top_ = 0.02f;
    waitMs_ = 100.0f;
    heldMs_ = 0.0f;
    struck_ = true;
}

void Trace::across(int16_t* y, float high) const {
    constexpr int kStep = kWidth / (kPoints - 1);
    const float unit = high / kUnit;
    for (int i = 0; i < kPoints - 1; ++i) {   // a curve through the points
        const float a = shape_[i ? i - 1 : 0], b = shape_[i], c = shape_[i + 1],
                    d = shape_[i + 2 < kPoints ? i + 2 : kPoints - 1];
        const float one = 0.5f * (c - a), two = 0.5f * (2.0f * a - 5.0f * b + 4.0f * c - d),
                    three = 0.5f * (3.0f * (b - c) + d - a);
        for (int k = 0; k < kStep; ++k) {
            const float t = (float)k * (1.0f / (float)kStep);
            *y++ = (int16_t)lroundf(unit * (b + t * (one + t * (two + t * three))));
        }
    }
}

void Trace::hear(const int16_t* ring, int head, float dtMs) {
    if (!ring || dtMs <= 0.0f) return;
    const Sound s{ring, head};
    const int fresh = (int)fminf(1000.0f, fmaxf(200.0f, dtMs * kPerMs));   // samples since the last picture
    const float loud = s.peak(kN - fresh, kN), before = s.peak(kN - 2 * fresh, kN - fresh);
    top_ = fmaxf(fmaxf(top_ - top_ * eased(dtMs, 8300.0f), loud), 0.003f);
    constexpr float kRange = 42.0f;   // dB from nothing to full
    const float up = fminf(1.0f, fmaxf(0.0f, 1.0f + 20.0f * log10f(fmaxf(loud, 1e-5f) / top_) / kRange));
    tall_ += (up * up - tall_) * eased(dtMs, up * up > tall_ ? 24.0f : 77.0f);
    if (loud < 0.006f * top_ + 0.0006f) {
        bright_ -= bright_ * eased(dtMs, 316.0f);
        return;
    }
    bright_ += (1.0f - bright_) * eased(dtMs, 48.0f);

    // A hit: the last shape stands until the stretch to be drawn holds only the new one.
    heldMs_ += dtMs;
    if (has_ && loud > 1.5f * before && loud > 0.12f * top_ && waitMs_ <= 0.0f && heldMs_ > 100.0f) {
        waitMs_ = kPicture + fminf(window_, 1400.0f) / kPerMs;
        struck_ = true;
    }
    if (waitMs_ > 0.0f && (waitMs_ -= dtMs) > 0.0f) return;

    float p = periodByCrossings(s);
    if (p <= 0.0f) {
        const float again = periodOf(s);
        p = again > 0.0f ? again : -p;
    }
    const bool anew = struck_ || !has_;
    if (p > 0.0f) period_ = anew ? p : period_ + (p - period_) * eased(dtMs, 115.0f);
    const float hz = spectrum::kRate / period_,
                cycles = fmaxf(2.0f, fminf(13.0f, 3.0f * powf(hz * (1.0f / 110.0f), 0.35f))),
                wide = fminf(1500.0f, cycles * period_);
    window_ = anew ? wide : window_ * powf(wide / window_, eased(dtMs, 93.0f));

    // Where it looks most like the last one drawn, else at its highest rise through the middle.
    // half of what each point is a mean of, of the page's width: no teeth
    constexpr float kSoft = 23.0f / (float)kWidth;
    const float half = fmaxf(1.5f, window_ * kSoft);
    const int last = kN - 3 - (int)(window_ + half),
              first = (int)fmaxf(half + 2.0f, (float)last - period_ * 1.1f - 8.0f);
    float middle = 0.0f;
    for (int i = 0; i < kN; ++i) middle += s[i];
    middle /= (float)kN;
    int best = last;
    float most = -1.0f, part = 0.0f;
    if (has_) {
        float ll = 1e-9f;
        for (const int16_t v : look_) ll += (float)v * (float)v;
        const auto like = [&](int q) {
            float ab = 0.0f, bb = 1e-9f;
            for (int i = 0; i < kLook; ++i) {
                const float v = s[q + (int)((float)i * window_ / (float)kLook)] - middle;
                ab += v * (float)look_[i];
                bb += v * v;
            }
            return ab / sqrtf(bb * ll);
        };
        for (int q = first; q <= last; q += 2)
            if (const float l = like(q); l > most) {
                most = l;
                best = q;
            }
        // between the samples: a high note's cycle is only a few of them
        const float a = like(best - 1), b = like(best + 1), bend = a + b - 2.0f * most;
        if (bend < -1e-6f) part = fmaxf(-1.0f, fminf(1.0f, 0.5f * (a - b) / bend));
    }
    const bool loose = has_ && !struck_ && most < 0.88f;   // it doesn't repeat
    if (!has_ || most < 0.45f) {
        float high = -1.0f;
        for (int q = first; q <= last; ++q) {
            if (s[q] > middle || s[q + 1] <= middle) continue;
            const float h = s.peak(q, q + (int)fminf(period_ * 0.5f, window_));
            if (h > high) {
                high = h;
                best = q;
                part = 0.0f;
            }
        }
    }
    way_ = !has_ ? 1.0f : struck_ ? 0.3f : loose ? 0.24f : fminf(1.0f, way_ + 0.07f);
    if (!loose || heldMs_ > 660.0f) {
        heldMs_ = 0.0f;
        struck_ = false;
        float g[kPoints], mean = 0.0f, high = 1e-6f;
        constexpr int kTaps = 8;
        for (int i = 0; i < kPoints; ++i) {
            const float q = (float)best + part + (float)i * window_ / (float)(kPoints - 1);
            float v = 0.0f, all = 0.0f;
            for (int k = -kTaps; k <= kTaps; ++k) {
                const float out = (float)k / (float)(kTaps + 1), w = (1.0f - out * out) * (1.0f - out * out);
                v += w * s.between(q + out * half);
                all += w;
            }
            g[i] = v / all;
            mean += g[i] / (float)kPoints;
        }
        for (const float v : g) high = fmaxf(high, fabsf(v - mean));
        for (int i = 0; i < kPoints; ++i) goal_[i] = (int16_t)(kUnit * (g[i] - mean) / high);
        float sharp = 1e-6f;
        for (int i = 0; i < kLook; ++i)
            sharp = fmaxf(sharp, fabsf(s.between((float)best + part + (float)i * window_ / (float)kLook) - middle));
        for (int i = 0; i < kLook; ++i) {
            const float v =
                kUnit * (s.between((float)best + part + (float)i * window_ / (float)kLook) - middle) / sharp;
            look_[i] = (int16_t)(has_ ? 0.4f * (float)look_[i] + 0.6f * v : v);
        }
        has_ = true;
    }
    const float go = way_ >= 1.0f ? 1.0f : 1.0f - powf(1.0f - way_, dtMs / kPicture);
    for (int i = 0; i < kPoints; ++i) shape_[i] = (int16_t)((float)shape_[i] + (float)(goal_[i] - shape_[i]) * go);
}

}   // namespace gfx
