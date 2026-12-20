// The shared exciter (design §2 rule 2, audit 02 §4): what strikes a body. Modal is the first user, String the second (engines/String.cpp). A mallet pulse
// whose width is the HARDNESS (a soft felt is a long, dark pulse; a stick a short, bright one) plus a burst of filtered noise (brushes, a rim's
// scrape, a stick's rattle). Its output goes into a resonator, never straight out, so its offset never reaches the mix. Inline only, so each
// engine keeps its own .cpp and its own inlining (one .cpp per unit). The noise is seeded per lane, so every hit of a lane is the same.
// A sample snippet as a third source waits for SampleLib (the Sample engine's stream); it is the same interface.
#pragma once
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

// All-zero bytes are an idle exciter.
struct State {
    float t, w;          // samples since the strike; the pulse's width (0: no pulse)
    float invW, height;  // 1/w; the pulse's height (unit area)
    float env, burstK;   // the noise burst's envelope
    float lp, lpA;       // one-pole low-pass on the noise: soft mallets give a dark burst
    uint32_t rng;
};

// Strike at velocity 0..1, with the hardness moved by `hardShift` (a listen, -1..1). The width is what the body weighs its modes with:
// width() after strike().
inline void strike(State& s, const Patch& p, float vel, float hardShift, uint8_t lane, float sr) {
    const float h = lean::fclamp(p.hardness + hardShift - p.velHard * (1.0f - vel), 0.0f, 1.0f);
    s.t = 0.0f;
    s.w = widthOf(h, sr);
    if (s.w < 1.0f) s.w = 1.0f;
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
