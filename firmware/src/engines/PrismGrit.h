// PRISM's GRIT stage: CATHODE's lo-fi converter as one self-contained piece (tests/ref/src/lean/LeanPart.cpp, the converter and its clock).
//   control  once a control block: the converter clock's DRIFT (a moving delay = a pitch wander, plus a level wobble) and WOW
//            (the same slow wander straight onto the pitch); returns the semitones to add to the voice's pitch.
//   block    per sample, before the filter: LOOP ERR (a delay that grows through each cycle and snaps back at the seam, a buzz at
//            the note), then the converter (sample-and-hold at RATE, mu-law COMPAND, BITS at each capture), the wet/dry MIX and
//            the drift's level ramp.
// The maths is lean's; mu-law runs on lean's fast log2/exp2 instead of logf/expm1f (round trip under 16 bits' step, and a
// capture costs ~40 cycles, not ~250). Seeds come from the hit's tick, so every hit wanders differently and a replay is identical; tick
// 0 on lane 0 takes lean's first-note seed (order 1), so a CATHODE A/B hears the same wander path, not just the same kind.
#pragma once
#include <math.h>
#include <stdint.h>

#include "lean/LeanDsp.h"

namespace engines {
namespace prism {
namespace grit {

// The compiled stage (in the patch). All zero: off.
struct Coef {
    float inc;        // converter captures per sample (1: no hold)
    float levels;     // quantiser half-levels, 2^(BITS-1) (0: no quantiser)
    float mix;        // wet share
    float mu, l2mu;   // COMPAND: mu (0: off) and log2(1 + mu)
    float drift, wow; // the clock's DRIFT and WOW, 0..1
    float loop;       // LOOP ERR x MIX (lean's amount)
    uint8_t on;       // anything to do in block()
    uint8_t conv;     // the converter runs (RATE, BITS or COMPAND)
    uint8_t move;     // DRIFT or WOW: control() runs
};

// Per voice.
struct State {
    lean::SlowNoise wow, flutter, lvl;
    float wowPrev;
    float phase, held;        // the converter's clock and the value it holds
    float seam, seamPrev;     // LOOP ERR's position through the cycle and the last input
    float cyc;                // the oscillator's cycles per sample this block (LOOP ERR's seam rate)
    float gain, gainStep;     // the drift's level, ramped across the control block
};

// From the parameters (BITS 1..15 on, RATE 10..440 hundreds of Hz on, the rest 0..1). sr: the sample rate.
inline void compile(Coef& c, int bits, int rate, float mix, float compand, float drift, float loopErr, float wow, float sr) {
    c = Coef{};
    const bool crush = bits > 0 && bits < 16, down = rate > 0 && rate < 441, comp = compand > 0.0f;
    if (mix <= 0.0f || !(crush || down || comp || drift > 0.0f || wow > 0.0f || loopErr > 0.0f)) return;
    c.mix = mix;
    c.inc = down ? 100.0f * (float)rate / sr : 1.0f;
    c.levels = crush ? powf(2.0f, (float)bits - 1.0f) : comp ? 32768.0f : 0.0f;   // COMPAND alone quantises at 16 bits, as lean's
    if (comp) { c.mu = 255.0f * compand; c.l2mu = log2f(1.0f + c.mu); }
    c.drift = drift; c.wow = wow;
    c.loop = loopErr * mix;
    c.conv = crush || down || comp;
    c.move = drift > 0.0f || wow > 0.0f;
    c.on = 1;
}

// At the note's start (a fresh voice): the wanders seeded from the hit, lean's segment lengths.
inline void start(State& s, uint32_t stamp, float sr) {
    s = State{};
    const uint32_t sd = 0x13579BDFu + stamp * 2654435761u;
    s.wow.seed(sd, (int)(sr / 2.7f));
    s.flutter.seed(sd ^ 0x9E3779B9u, (int)(sr / 11.0f));
    s.lvl.seed(sd + 0x6D2B79F5u, (int)(sr / 1.3f));
    s.wowPrev = 0.7f * s.wow.at() + 0.3f * s.flutter.at();
    s.gain = 1.0f;
}

// Once a control block of n samples, before the pitch is read: the semitones DRIFT and WOW add.
inline float control(State& s, const Coef& c, int n, float sr) {
    if (!c.move) return 0.0f;
    const float wowNow = s.wow.advance(n);
    float st = 0.8f * c.wow * wowNow;
    const float mp = 0.7f * wowNow + 0.3f * s.flutter.advance(n);
    st += 17.312340f * (-(0.0012f * sr) * c.drift * (mp - s.wowPrev) / (float)n);   // a delay moving by d samples: a ratio, in semitones
    s.wowPrev = mp;
    const float g1 = 1.0f + 0.15f * c.drift * s.lvl.advance(n);
    s.gainStep = (g1 - s.gain) / (float)n;
    return st;
}

inline float encode(float x, const Coef& c) {   // mu-law, sign kept
    const float a = lean::fastLog2(1.0f + c.mu * fabsf(x)) / c.l2mu;
    return x < 0.0f ? -a : a;
}
inline float decode(float q, const Coef& c) {
    const float a = (lean::fastExp2(fabsf(q) * c.l2mu) - 1.0f) / c.mu;
    return q < 0.0f ? -a : a;
}

// The stage's share of a voice, in cost units (QEMU, engine.prism.va.grit and its parts, 2026-12-21): the converter 0.15, mu-law 0.29 a
// capture per sample, LOOP ERR 0.06, DRIFT and WOW 0.02.
inline float cost(const Coef& c) {
    if (!c.on) return 0.0f;
    return (c.conv ? 0.15f : 0.0f) + (c.mu > 0.0f ? 0.29f * c.inc : 0.0f) + (c.loop > 0.0f ? 0.06f : 0.0f) + (c.move ? 0.02f : 0.0f);
}

// The converter over m samples; G: the drift's level ramp rides along (else the gain is 1 and costs nothing).
template <bool G>
inline void convert(State& s, const Coef& c, float* buf, int m) {
    const float inc = c.inc, lv = c.levels, mix = c.mix, dg = s.gainStep;
    const bool comp = c.mu > 0.0f;
    float ph = s.phase, held = s.held, g = s.gain;
    for (int j = 0; j < m; ++j) {
        const float x = buf[j];
        ph += inc;
        if (ph >= 1.0f) {
            ph -= 1.0f;
            float q = comp ? encode(x, c) : x;
            if (lv > 0.0f) q = (float)lrintf(q * lv) / lv;
            held = comp ? decode(q, c) : q;
        }
        const float y = x + mix * (held - x);
        if (G) { buf[j] = y * g; g += dg; } else buf[j] = y;
    }
    s.phase = ph; s.held = held;
    if (G) s.gain = g;
}

// m samples in place (m <= the control block). Only when c.on.
inline void block(State& s, const Coef& c, float* buf, int m) {
    if (c.loop > 0.0f) {
        const float inc = fminf(s.cyc, 0.5f), amt = c.loop;
        float seam = s.seam, prev = s.seamPrev;
        for (int j = 0; j < m; ++j) {
            const float x = buf[j];
            buf[j] = x + amt * seam * (prev - x);
            prev = x;
            seam += inc;
            if (seam >= 1.0f) seam -= 1.0f;
        }
        s.seam = seam; s.seamPrev = prev;
    }
    if (c.conv) {
        if (c.drift > 0.0f) convert<true>(s, c, buf, m);
        else convert<false>(s, c, buf, m);
    } else if (c.drift > 0.0f) {
        float g = s.gain;
        for (int j = 0; j < m; ++j) { buf[j] *= g; g += s.gainStep; }
        s.gain = g;
    }
}

}  // namespace grit
}  // namespace prism
}  // namespace engines
