// The shared exciter: what strikes a body (MODAL, STRING). A mallet pulse whose width is the HARDNESS, plus a burst of
// filtered noise (brushes, a rim's scrape, a stick's rattle); BOUNCE and RISE are more pulses. Its output goes into a
// resonator, never straight out, so its offset never reaches the mix. Inline only, so each engine keeps its own .cpp
// and its own inlining. The noise is seeded per lane: every hit of a lane is the same.
#pragma once
#include <math.h>
#include <stdint.h>

#include "core/Random.h"
#include "engines/EngineDsp.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace exciter {

// The exciter's knobs as an engine stores them, 0..1000 unless said (each engine has its own parameter indices and
// hands the values over). HARDNESS soft felt to hard stick. BURST in ms, the noise's -60 dB time. VEL HARD: how much
// softer the mallet of a soft hit is. BOUNCE: how lively the stick falls again, each time lower and sooner. RISE in ms:
// how long it leans in before the hit is all there. SCATTER: how far round POSITION the hits land. NOISE TONE
// -1000..1000, dark to bright; at 0 the noise follows the stick.
struct Knobs {
    int16_t hardness, noise, burst, velHard, bounce, rise, scatter, noiseTone;
};

// For what runs at compile and strike time only, never per sample: for size, flash is the scarcer resource.
#if defined(__GNUC__) && !defined(__clang__)
#define EXCITER_COLD __attribute__((optimize("Os")))
#else
#define EXCITER_COLD
#endif

constexpr float kWidestMs = 5.0f;   // HARDNESS 0: a felt mallet's contact time
constexpr float kWidthOct = 6.6f;   // HARDNESS 1000 is 2^-6.6 of that: 0.05 ms, about two samples at 44.1 kHz
// NOISE 1000 drives a body about as hard as the pulse does (measured on MODAL's presets)
constexpr float kNoiseGain = 0.12f;

// BOUNCE 1000: what each fall keeps of the one before, in force and in time
constexpr float kHopMost = 0.75f;
constexpr float kGapMs = 50.0f, kGapMoreMs = 150.0f;   // the first gap at BOUNCE 0, and what 1000 adds
constexpr float kHopLeast = 0.04f, kGapLeastMs = 10.0f;   // under either the stick lies still
constexpr float kTopOct = 4.0f;   // NOISE TONE +-1000: octaves the noise's top moves
// NOISE TONE 1000 takes away what this one-pole lets through (up to 4.8 kHz)
constexpr float kLowA = 0.5f;

// A hit of `hard` 0..1. A stick thrown harder is longer in the air.
struct Falls {
    float keeps, gapMs;
};
inline Falls fallsOf(float bounce, float hard) {
    return {kHopMost * sqrtf(bounce), (kGapMs + kGapMoreMs * bounce) * (0.6f + 0.4f * hard)};
}

struct Patch {
    float hardness;   // 0..1
    float velHard;   // 0..1
    float noise;   // the burst's peak level (the knob squared: the low half stays a tint)
    float burstK;   // the burst's envelope, per sample
    float sr, invSr;
    float bounce;   // 0..1 (0: the stick stays down)
    float rise;   // samples the stick leans in (0: it snaps)
    float scatter;   // the most a hit lands off POSITION
    float top, thin;   // NOISE TONE: a factor on the noise's top (1: unmoved); the share of its low part taken away
};

inline void compile(const Knobs& k, float sr, Patch& p) {
    p.hardness = lean::fclamp((float)k.hardness * 0.001f, 0.0f, 1.0f);
    p.velHard = lean::fclamp((float)k.velHard * 0.001f, 0.0f, 1.0f);
    const float nz = lean::fclamp((float)k.noise * 0.001f, 0.0f, 1.0f);
    p.noise = kNoiseGain * nz * nz;
    const float n = (float)(k.burst > 1 ? k.burst : 1) * 0.001f * sr;
    p.burstK = lean::fastExp2(dsp::kLn1e3 * 1.44269504f / n);   // -60 dB over BURST
    p.sr = sr;
    p.invSr = 1.0f / sr;
    p.bounce = lean::fclamp((float)k.bounce * 0.001f, 0.0f, 1.0f);
    const float tone = lean::fclamp((float)k.noiseTone * 0.001f, -1.0f, 1.0f);
    // (held: a longer one is more rubs than their count holds)
    p.rise = lean::fclamp((float)k.rise * 0.001f, 0.0f, 1.0f) * sr;
    p.scatter = lean::fclamp((float)k.scatter * 0.0005f, 0.0f, 0.5f);
    p.top = tone != 0.0f ? lean::fastExp2(kTopOct * tone) : 1.0f;
    p.thin = tone > 0.0f ? tone : 0.0f;
    if (p.rise > 0.0f) {   // the noise leans in with the stick: longer, so softer, at the same loudness in the body
        const float e = 1.0f / (1.0f - p.burstK * p.burstK);
        p.noise *= sqrtf(e / (e + p.rise * (1.0f / 3.0f)));
    }
}

constexpr core::Tick kTicksTold = (1u << 25) - 1;   // what the ring of hits keeps of a tick (app/HitRing.h)
// Where in SCATTER's width a hit lands, -1..1: the same for the same hit of a song. The scene asks too.
constexpr float landing(uint8_t lane, core::Tick tick) {
    return (float)(int32_t)core::rnd(0, lane, tick & kTicksTold, core::purpose::Scatter) * (1.0f / 2147483648.0f);
}

// Seconds a hit lasts from its start, for a body that rings `body` seconds after one strike: the longest of the falls,
// after RISE.
EXCITER_COLD inline float lasts(const Patch& p, float body) {
    const Falls f = fallsOf(p.bounce, 1.0f);
    float longest = body, at = 0.0f, force = f.keeps, gap = f.gapMs;
    while (force > kHopLeast && gap > kGapLeastMs) {
        at += gap * 0.001f;
        gap *= f.keeps;
        const float t = at + body * (1.0f + lean::fastLog2(force) * 0.1003433f);   // (over log2 of 1000)
        if (t > longest) longest = t;
        force *= f.keeps;
    }
    return longest + p.rise * p.invSr;
}

// In samples, for a hardness 0..1.
inline float widthOf(float hardness, float sr) {
    return kWidestMs * 0.001f * sr * lean::fastExp2(-kWidthOct * hardness);
}

// The magnitude of the pulse's spectrum at f cycles per sample, relative to its value at 0, for a continuous half-sine
// of width w. Only for a body to predict its modes' amplitudes: the pulse itself does the filtering.
inline float pulseGain(float w, float f) {
    const float x = 2.0f * f * w;
    const float d = 1.0f - x * x;   // |cos(pi f w) / (1 - x^2)|, with the removable point at x = 1 (value pi/4)
    if (d < 1e-3f && d > -1e-3f) return 0.78539816f;
    const float g = lean::fastSinCycles(0.5f * f * w + 0.25f) / d;
    return g < 0.0f ? -g : g;
}

// The same, exact, for the pulse as fill() writes it: whole samples t = 0, 1, .. while t < w. Its nulls are not where
// pulseGain has them, so at a high f and few samples a body that weighs its modes by pulseGain predicts a near-null and
// is normalised far over its real level. |sum sin(a t) e^-ibt| = |G(a - b) - G(-a - b)| / 2, G the geometric sum, whose
// two phases differ by a (n - 1) at every b. A mode costs four sines: a knob turn asks for twelve modes in one block.
struct SampledPulse {
    float n, scale;   // the samples the pulse spans; half its height
    // sine and cosine of a / 2 and of n a / 2; the cosine of the angle between the two sums
    float s, c, sn, cn, between;
    explicit SampledPulse(float w) {
        const float half = 0.5f / w;   // the half-sine's frequency, cycles per sample
        n = (float)((int)w + ((float)(int)w < w ? 1 : 0));
        scale = 0.78539816f / w;   // the height is pi / (2 w)
        s = lean::fastSinCycles(0.5f * half);
        c = lean::fastSinCycles(0.5f * half + 0.25f);
        sn = lean::fastSinCycles(0.5f * n * half);
        cn = lean::fastSinCycles(0.5f * n * half + 0.25f);
        between = lean::fastSinCycles(half * (n - 1.0f) + 0.25f);
    }
    float gain(float f) const {
        if (n < 2.0f) return 0.0f;   // t = 0 only: sin(0), no pulse at all
        const float x = 0.5f * f, y = n * x;
        const float fs = lean::fastSinCycles(x), fc = lean::fastSinCycles(x + 0.25f), gs = lean::fastSinCycles(y),
                    gc = lean::fastSinCycles(y + 0.25f);
        // G(a - b); G(-a - b), its sign in num and den alike
        const float d1 = sum(sn * gc - cn * gs, s * fc - c * fs), d2 = sum(sn * gc + cn * gs, s * fc + c * fs);
        const float p = d1 * d1 + d2 * d2 - 2.0f * d1 * d2 * between;
        return p > 0.0f ? scale * sqrtf(p) : 0.0f;
    }
    float sum(float num, float den) const { return den < 1e-6f && den > -1e-6f ? n : num / den; }
};

// What a mode at f swings to WHILE the pulse is on it, relative to the pulse's area: past f w = 1/2 the pulse pushes
// the mode, then pulls it back, so a soft mallet on a high body peaks during the strike far above what it leaves
// ringing. A bound, 0-15% over the measured one.
inline float pulsePeakGain(float w, float f, float ringing) {
    const float q = f * w;
    if (q <= 0.5f) return ringing;
    const float iq = 1.0f / q, t = iq * (0.25f + 0.19f * iq);
    const float b = t < 1.0f ? t : 1.0f;
    return b > ringing ? b : ringing;
}

// The noise burst's expected power in a body's mode whose radius per sample is r: white noise in [-1, 1) (variance 1/3)
// through the burst's low-pass for a pulse of width w, under its envelope. A body that normalises its modes by the
// pulse alone boosts the burst where the pulse is weak (a soft mallet, a high body), so it must weigh this in too. In
// two parts: what the radius gives (`in`), and the low-pass's gain at a frequency, by versine(f) = 1 - cos(2 pi f),
// which an octave up is 2 v (2 - v).
inline float versine(float f) {
    const float h = lean::fastSinCycles(0.5f * f);
    return 2.0f * h * h;
}
struct BurstPower {
    // the peak's power through the low-pass's gain; its coefficient squared; twice its pole; the envelope; what NOISE
    // TONE thins
    float peak, a2, b2, k, c, d;
    BurstPower(const Patch& p, float w) {
        const float a = lean::fclamp(4.0f * p.top / w, 1e-6f, 1.0f), left = 1.0f - p.thin;
        c = left * left * (kLowA * kLowA);
        d = 2.0f * (1.0f - p.thin * kLowA) * (1.0f - kLowA);
        a2 = a * a;
        b2 = 2.0f * (1.0f - a);
        k = p.burstK;
        peak = p.noise > 0.0f ? p.noise * p.noise * a2 * (1.0f / 3.0f) : 0.0f;
    }
    float in(float r) const {
        const float e = k * r;
        return peak / (1.0f - e * e);
    }
    float at(float in, float versine) const {
        const float p = in / (a2 + b2 * versine);
        return c == kLowA * kLowA ? p : p * (c + d * versine) / (kLowA * kLowA + 2.0f * (1.0f - kLowA) * versine);
    }
};

// What NOISE TONE's thinning leaves of the noise's power, for a low-pass of coefficient a: exact, from the two impulse
// responses.
EXCITER_COLD inline float thinned(float thin, float a) {
    const float q = 1.0f - kLowA, pq = (1.0f - a) * q;
    return 1.0f + thin * (thin * kLowA * kLowA * (1.0f + pq) / (1.0f - q * q) - 2.0f * kLowA) / (1.0f - pq);
}

// All-zero bytes are an idle exciter.
struct State {
    float t, w;   // samples since the strike; the pulse's width (0: no pulse)
    float invW, height;   // 1/w; the pulse's height (unit area)
    float env, burstK;
    float lp, lpA;   // the noise's one-pole low-pass
    float low, thin;   // NOISE TONE: the noise's low part, and the share of it taken away
    float force;   // this pulse's share of the hit
    float next, gap;   // samples until the next pulse (0: none to come); the gap after it, for BOUNCE
    float fall, keeps;   // BOUNCE: the last fall's force, and what the next keeps of it
    // RISE: from one rub to the next (a body whose pitch moves keeps it at `turns` of its own); the last one's force
    float step, push;
    float turns;
    float up, upLeft;   // RISE: what the noise's envelope gains a sample, and for how many more
    float hard, shift;   // the hit's velocity and its hardness listen, for the pulses to come
    uint32_t rng;
    uint16_t rubs, rubsAll;   // RISE: the pulses to come before the hit is all there, and how many it has
};

// In samples, for a strike at velocity 0..1, the hardness moved by `hardShift` (a listen, -1..1).
inline float strikeWidth(const Patch& p, float vel, float hardShift, float sr) {
    const float w = widthOf(lean::fclamp(p.hardness + hardShift - p.velHard * (1.0f - vel), 0.0f, 1.0f), sr);
    return w < 1.0f ? 1.0f : w;
}

// The pulse to come, for a stick that lands at velocity 0..1.
inline void aim(State& s, const Patch& p, float vel) {
    s.w = strikeWidth(p, vel, s.shift, p.sr);
    s.invW = 1.0f / s.w;
    s.height = 1.57079633f * s.invW;   // pi / (2 w): the half-sine's area is 1
    // two octaves over the pulse's corner
    s.lpA = lean::fclamp(4.0f * p.top * s.invW, 0.0f, 1.0f);
}

// Strike at velocity 0..1, the hardness and BOUNCE moved by listens, -1..1. s.w is then the width the body weighs its
// modes with. A body asks for rub() after it when the patch has a rise.
inline void strike(State& s, const Patch& p, float vel, float hardShift, float bounceShift, uint8_t lane) {
    s.hard = vel;
    s.shift = hardShift;
    aim(s, p, vel);
    s.t = 0.0f;
    s.env = p.noise > 0.0f ? p.noise : 0.0f;
    s.burstK = p.burstK;
    s.lp = s.low = 0.0f;
    s.thin = p.thin;
    s.rng = dsp::laneSeed(lane, 7);
    s.force = s.fall = 1.0f;
    s.rubs = 0;
    s.up = s.upLeft = 0.0f;
    s.keeps = s.gap = s.next = 0.0f;
    if (const float b = lean::fclamp(p.bounce + bounceShift, 0.0f, 1.0f); b > 0.0f) {
        const Falls f = fallsOf(b, vel);
        s.keeps = f.keeps;
        s.next = s.gap = f.gapMs * 0.001f * p.sr;
    }
}

// RISE: a pulse for every turn of the body (`period` samples), each a little stronger, so the ring swells and the hit
// is all there after the rise. ringS: how long the body rings (-60 dB); what it loses meanwhile is made up, as far as
// one pulse goes. more: how much stronger the rubs are, for a body whose other modes don't fall in with them.
EXCITER_COLD inline void rub(State& s, const Patch& p, float period, float ringS, float more = 1.0f) {
    // In samples; no body turns faster. A smaller `period`, or none, comes of a value from outside its knob's range,
    // and the search below would never end (a float stops counting at 2^24): the rubs then come a pulse's width apart.
    constexpr float kLeastTurn = 1.0f / 1024.0f;
    if (!(period >= kLeastTurn)) period = s.w > (float)lean::kCtl ? s.w : (float)lean::kCtl;
    float turns = 1.0f;
    // (no pulse starts inside another)
    while (turns * period < s.w || turns * period < (float)lean::kCtl) turns += 1.0f;
    s.turns = turns;
    s.step = turns * period;
    s.rubsAll = s.rubs = (uint16_t)(p.rise / s.step);
    s.upLeft = p.rise;
    const float x = 6.907755f * p.rise * p.invSr / ringS;   // what the body loses over the rise, in nepers
    // A swell as high as the hit holds 1 + 2x/3 times its power: two fifths of those dB are taken back, so the peak
    // eases down.
    const float ease = lean::fastExp2(-0.2f * lean::fastLog2(1.0f + x * (2.0f / 3.0f)));
    s.env *= ease;
    s.up = s.env / p.rise;
    s.env = s.up;
    if (s.rubs == 0) return;
    const float kept =
        x > 0.05f ? (1.0f - (1.0f - lean::fastExp2(-1.44269504f * x)) / x) / x : 0.5f - x * (1.0f / 6.0f);
    const float sum = kept * (float)(s.rubsAll + 1);
    s.push = ease * (sum > more ? more / sum : 1.0f);
    s.force = s.push / (float)(s.rubsAll + 1);
    s.next = s.step;
}

inline bool active(const State& s) { return s.t < s.w || s.env > 1e-6f || s.next > 0.0f || s.upLeft > 0.0f; }

// The next pulse: a rub, or the stick falls again. late: how far past its time the sample is that it starts on.
__attribute__((noinline)) inline void again(State& s, const Patch& p, float late) {
    if (s.rubs > 0) {
        --s.rubs;
        s.force = s.push * (float)(s.rubsAll + 1 - s.rubs) / (float)(s.rubsAll + 1);
        s.next = s.rubs > 0 ? s.step - late : s.gap > 0.0f ? s.gap - late : 0.0f;
        s.t = late;
        return;
    }
    s.fall *= s.keeps;
    s.gap *= s.keeps;
    s.next = 0.0f;
    if (s.fall < kHopLeast) return;
    s.force = s.fall;
    s.t = late;
    aim(s, p, s.hard * s.fall);
    s.env = fmaxf(s.env, p.noise * s.fall);
    if (s.gap > kGapLeastMs * 0.001f * p.sr) s.next = s.gap - late;
}

// the samples until a time that falls between two
inline int whole(float x) {
    const int n = (int)x;
    return (float)n < x ? n + 1 : n;
}

// n samples of the noise into x (overwritten): low-passed, under its envelope. The first loop is NOISE TONE's and
// RISE's.
inline void burst(State& s, float nv, float* x, int n) {
    float env = s.env, lp = s.lp;
    const float a = s.lpA;
    uint32_t rng = s.rng;
    int i = 0;
    if (s.thin > 0.0f || s.upLeft > 0.0f) {
        const float k = s.upLeft > 0.0f ? 1.0f : s.burstK, up = s.upLeft > 0.0f ? s.up : 0.0f, thin = s.thin;
        float low = s.low;
        for (; i < n && env > 1e-6f; ++i) {
            lp += a * (dsp::white(rng) - lp);
            low += kLowA * (lp - low);
            x[i] = nv * env * (lp - thin * low);
            env = env * k + up;
        }
        s.low = low;
    } else {
        const float k = s.burstK;
        for (; i < n && env > 1e-6f; ++i) {
            lp += a * (dsp::white(rng) - lp);
            x[i] = nv * env * lp;
            env *= k;
        }
    }
    for (; i < n; ++i) x[i] = 0.0f;
    s.env = env > 1e-6f ? env : 0.0f;
    s.lp = lp;
    s.rng = rng;
}

// Writes m samples of excitation into x (overwritten), the pulse scaled by vel and the burst by noiseVel (STRING sets
// the two apart: its loop does not weigh the pulse by its area). Returns false (and writes zeros) while the stick is
// off the body: active() says whether it comes back.
inline bool fill(State& s, const Patch& p, float vel, float* x, int m, float noiseVel) {
    bool wrote = false;
    for (int j = 0; j < m;) {
        int stop = m;
        const bool rising = s.upLeft > 0.0f;
        if (s.next > 0.0f && s.next < (float)(m - j)) stop = j + whole(s.next);
        if (rising && s.upLeft < (float)(stop - j)) stop = j + whole(s.upLeft);
        const int run = stop - j;
        if (s.t < s.w || s.env > 1e-6f) {
            wrote = true;
            burst(s, noiseVel, x + j, run);
            float t = s.t;
            const float w = s.w, invW = s.invW, hgt = s.height * vel * s.force;
            for (int i = j; i < stop && t < w; ++i, t += 1.0f) x[i] += hgt * lean::fastSinCycles(0.5f * t * invW);
            s.t = t;   // (past the width it says only that the pulse is over)
            j = stop;
        } else {
            for (; j < stop; ++j) x[j] = 0.0f;
        }
        if (rising) s.upLeft -= (float)run;
        if (s.next > 0.0f) {
            const float left = s.next - (float)run;
            if (left <= 0.0f) again(s, p, -left);
            else s.next = left;
        }
    }
    return wrote;
}
inline bool fill(State& s, const Patch& p, float vel, float* x, int m) { return fill(s, p, vel, x, m, vel); }

}   // namespace exciter
}   // namespace engines
