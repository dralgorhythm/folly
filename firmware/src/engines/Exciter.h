// The shared exciter (design §2 rule 2, audit 02 §4): what strikes a body. Modal is the first user, String the second (engines/String.cpp). A mallet pulse
// whose width is the HARDNESS (a soft felt is a long, dark pulse; a stick a short, bright one) plus a burst of filtered noise (brushes, a rim's
// scrape, a stick's rattle). Its output goes into a resonator, never straight out, so its offset never reaches the mix. Inline only, so each
// engine keeps its own .cpp and its own inlining (one .cpp per unit). The noise is seeded per lane, so every hit of a lane is the same.
// A sample snippet as a third source waits for SampleLib (the Sample engine's stream); it is the same interface.
#pragma once
#include <math.h>
#include <stdint.h>

#include "engines/EngineDsp.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace exciter {

// The exciter's knobs as an engine stores them (each engine keeps its own parameter indices and hands the four values over).
// HARDNESS 0..1000 (soft felt to hard stick), NOISE 0..1000, BURST in ms (the noise's -60 dB time), VEL HARD 0..1000 (how much a soft hit is
// also a softer mallet: velocity to timbre, audit 02 §3).
struct Knobs { int16_t hardness, noise, burst, velHard; };

constexpr float kWidestMs = 5.0f;     // HARDNESS 0: a felt mallet's contact time
constexpr float kWidthOct = 6.6f;     // HARDNESS 1000 is 2^-6.6 of that: 0.05 ms, about two samples at 44.1 kHz
constexpr float kNoiseGain = 0.12f;   // NOISE 1000 drives a body about as hard as the pulse does (measured on the Modal presets)

struct Patch {
    float hardness;      // 0..1
    float velHard;       // 0..1
    float noise;         // the burst's peak level (the knob squared: the low half stays a tint)
    float burstK;        // the burst's envelope, per sample
    float invSr;
};

inline void compile(const Knobs& k, float sr, Patch& p) {
    p.hardness = lean::fclamp((float)k.hardness * 0.001f, 0.0f, 1.0f);
    p.velHard = lean::fclamp((float)k.velHard * 0.001f, 0.0f, 1.0f);
    const float nz = lean::fclamp((float)k.noise * 0.001f, 0.0f, 1.0f);
    p.noise = kNoiseGain * nz * nz;
    const float n = (float)(k.burst > 1 ? k.burst : 1) * 0.001f * sr;
    p.burstK = lean::fastExp2(dsp::kLn1e3 * 1.44269504f / n);   // -60 dB over BURST
    p.invSr = 1.0f / sr;
}

// The pulse's width in samples for a hardness 0..1.
inline float widthOf(float hardness, float sr) { return kWidestMs * 0.001f * sr * lean::fastExp2(-kWidthOct * hardness); }

// The magnitude of the pulse's spectrum at f cycles per sample, relative to its value at 0: a half-sine of width w passes everything below
// about 1/w and falls 12 dB per octave above it, with nulls between its side lobes. The pulse itself does the filtering when it strikes a body;
// a body uses this only to predict its modes' amplitudes (its gain scale and its tail).
inline float pulseGain(float w, float f) {
    const float x = 2.0f * f * w;
    const float d = 1.0f - x * x;   // |cos(pi f w) / (1 - x^2)|, with the removable point at x = 1 (value pi/4)
    if (d < 1e-3f && d > -1e-3f) return 0.78539816f;
    const float g = lean::fastSinCycles(0.5f * f * w + 0.25f) / d;
    return g < 0.0f ? -g : g;
}

// The predictions below run at compile and strike time only, never per sample: compiled for size (flash is the scarcer resource).
#if defined(__GNUC__) && !defined(__clang__)
#define EXCITER_COLD __attribute__((optimize("Os")))
#else
#define EXCITER_COLD
#endif

// The same, for the pulse as fill() writes it: whole samples t = 0, 1, .. while t < w, each the half-sine's height (unit area). Its spectrum's
// nulls are not where the continuous half-sine's are (pulseGain), and at high f / few samples the two part a long way: a body that weighs its
// modes by pulseGain there predicts a near-null and is normalised far over its real level (#499, #502). Exact, from the closed form of the
// sampled sine's spectrum: |sum sin(a t) e^-ibt| = |G(a - b) - G(-a - b)| / 2, G the geometric sum, whose two phases differ by a (n - 1) at
// every b. What belongs to the pulse alone is worked out once, so a mode costs four sines: a knob turn asks for twelve modes in one block.
struct SampledPulse {
    float n, scale;               // the samples the pulse spans; half its height
    float s, c, sn, cn, between;  // sine and cosine of a / 2 and of n a / 2; the cosine of the angle between the two sums
    explicit SampledPulse(float w) {
        const float half = 0.5f / w;   // the half-sine's frequency, cycles per sample
        n = (float)((int)w + ((float)(int)w < w ? 1 : 0));
        scale = 0.78539816f / w;       // the height is pi / (2 w)
        s = lean::fastSinCycles(0.5f * half); c = lean::fastSinCycles(0.5f * half + 0.25f);
        sn = lean::fastSinCycles(0.5f * n * half); cn = lean::fastSinCycles(0.5f * n * half + 0.25f);
        between = lean::fastSinCycles(half * (n - 1.0f) + 0.25f);
    }
    float gain(float f) const {
        if (n < 2.0f) return 0.0f;     // t = 0 only: sin(0), no pulse at all
        const float x = 0.5f * f, y = n * x;
        const float fs = lean::fastSinCycles(x), fc = lean::fastSinCycles(x + 0.25f), gs = lean::fastSinCycles(y), gc = lean::fastSinCycles(y + 0.25f);
        const float d1 = sum(sn * gc - cn * gs, s * fc - c * fs), d2 = sum(sn * gc + cn * gs, s * fc + c * fs);   // G(a - b); G(-a - b), its sign in num and den alike
        const float p = d1 * d1 + d2 * d2 - 2.0f * d1 * d2 * between;
        return p > 0.0f ? scale * sqrtf(p) : 0.0f;
    }
    float sum(float num, float den) const { return den < 1e-6f && den > -1e-6f ? n : num / den; }
};

// What a mode at f swings to WHILE the pulse is on it, relative to the pulse's area: once f w passes 1/2 the pulse first pushes the mode, then
// (as it turns) pulls it back, so a soft mallet on a high body peaks during the strike far above what it leaves ringing (pulseGain): 12.8
// against 0.08 on a WOOD at the top of TUNE (#499). A bound on the running sum's largest magnitude for the continuous half-sine, 0.25/q +
// 0.19/q^2 for q = f w over 1/2 (within 0-15% over it, measured), the ringing amplitude below.
inline float pulsePeakGain(float w, float f, float ringing) {
    const float q = f * w;
    if (q <= 0.5f) return ringing;
    const float iq = 1.0f / q, t = iq * (0.25f + 0.19f * iq);
    const float b = t < 1.0f ? t : 1.0f;
    return b > ringing ? b : ringing;
}

// The noise burst's expected amplitude in a body's mode at f cycles per sample whose radius per sample is r (it rings while the burst goes on):
// white noise in [-1, 1) (variance 1/3) through the burst's one-pole low-pass at its corner for a pulse of width w, under its envelope from
// its peak p.noise falling by p.burstK a sample. A body that normalises its modes by the pulse alone boosts the burst with them where the
// pulse is weak (a soft mallet, a high body): weighing the burst in too keeps NOISE gain-matched (#499). In two parts, as a power: what the
// mode's radius gives (`in`), and the low-pass's gain at a frequency, by versine(f) = 1 - cos(2 pi f), which an octave up is 2 v (2 - v).
inline float versine(float f) { const float h = lean::fastSinCycles(0.5f * f); return 2.0f * h * h; }
struct BurstPower {
    float peak, a2, b2, k;   // the peak's power through the low-pass's gain; its coefficient squared; twice its pole; the envelope
    BurstPower(const Patch& p, float w) {
        const float a = lean::fclamp(4.0f / w, 1e-6f, 1.0f);
        a2 = a * a; b2 = 2.0f * (1.0f - a); k = p.burstK;
        peak = p.noise > 0.0f ? p.noise * p.noise * a2 * (1.0f / 3.0f) : 0.0f;
    }
    float in(float r) const { const float e = k * r; return peak / (1.0f - e * e); }
    float at(float in, float versine) const { return in / (a2 + b2 * versine); }
};

// All-zero bytes are an idle exciter.
struct State {
    float t, w;          // samples since the strike; the pulse's width (0: no pulse)
    float invW, height;  // 1/w; the pulse's height (unit area)
    float env, burstK;   // the noise burst's envelope
    float lp, lpA;       // one-pole low-pass on the noise: soft mallets give a dark burst
    uint32_t rng;
};

// The pulse's width for a strike at velocity 0..1, with the hardness moved by `hardShift` (a listen, -1..1).
inline float strikeWidth(const Patch& p, float vel, float hardShift, float sr) {
    const float w = widthOf(lean::fclamp(p.hardness + hardShift - p.velHard * (1.0f - vel), 0.0f, 1.0f), sr);
    return w < 1.0f ? 1.0f : w;
}

// Strike at velocity 0..1, with the hardness moved by `hardShift` (a listen, -1..1). The width is what the body weighs its modes with:
// width() after strike().
inline void strike(State& s, const Patch& p, float vel, float hardShift, uint8_t lane, float sr) {
    s.t = 0.0f;
    s.w = strikeWidth(p, vel, hardShift, sr);
    s.invW = 1.0f / s.w;
    s.height = 1.57079633f * s.invW;   // pi / (2 w): the half-sine's area is 1
    s.env = p.noise > 0.0f ? p.noise : 0.0f;
    s.burstK = p.burstK;
    // the burst's low-pass sits two octaves over the pulse's corner, clamped under Nyquist
    s.lpA = lean::fclamp(4.0f * s.invW, 0.0f, 1.0f);
    s.lp = 0.0f;
    s.rng = dsp::laneSeed(lane, 7);
}

inline bool active(const State& s) { return s.t < s.w || s.env > 1e-6f; }

// Writes m samples of excitation into x (overwritten), the pulse scaled by vel and the burst by noiseVel (a body that does not weigh the pulse
// by its area, as String's loop does not, sets the two apart; by default both are vel). Returns false (and writes zeros) once both parts are over.
inline bool fill(State& s, float vel, float* x, int m, float noiseVel) {
    if (!active(s)) {
        for (int j = 0; j < m; ++j) x[j] = 0.0f;
        return false;
    }
    float t = s.t, env = s.env, lp = s.lp;
    const float w = s.w, invW = s.invW, hgt = s.height * vel, k = s.burstK, a = s.lpA, nv = noiseVel;
    uint32_t rng = s.rng;
    for (int j = 0; j < m; ++j) {
        float y = 0.0f;
        if (t < w) y = hgt * lean::fastSinCycles(0.5f * t * invW);
        if (env > 1e-6f) {
            lp += a * (dsp::white(rng) - lp);
            y += nv * env * lp;
            env *= k;
        } else {
            env = 0.0f;
        }
        x[j] = y;
        t += 1.0f;
    }
    s.t = t; s.env = env; s.lp = lp; s.rng = rng;
    return true;
}
inline bool fill(State& s, float vel, float* x, int m) { return fill(s, vel, x, m, vel); }

}  // namespace exciter
}  // namespace engines
