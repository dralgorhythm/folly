// PRISM's GRIT stage: CATHODE's lo-fi converter and the clock that drives it.
//   control  once a control block: the clock's DRIFT (pitch wander and level wobble) and WOW (pitch only), in semitones
//   to add to the voice's pitch. block    per sample, before the filter: LOOP ERR (a delay that grows through each
//   cycle and snaps back, a buzz at the note), then the converter
//            (sample-and-hold at RATE, mu-law COMPAND, BITS), MIX and the level wobble.
// Seeds come from the hit's tick: every hit wanders differently, and a replay is identical.
#pragma once
#include <math.h>
#include <stdint.h>

#include "lean/LeanDsp.h"

namespace engines {
namespace prism {
namespace grit {

// The compiled stage (in the patch). All zero: off.
struct Coef {
    float inc;   // captures per sample (1: no hold)
    float levels;   // quantiser half-levels, 2^(BITS-1) (0: no quantiser)
    float mix;
    float mu, l2mu;   // COMPAND: mu (0: off) and log2(1 + mu)
    float drift, wow;   // 0..1
    float loop;   // LOOP ERR x MIX
    uint8_t on;
    uint8_t conv;   // the converter runs (RATE, BITS or COMPAND)
    uint8_t move;   // DRIFT or WOW: control() runs
};

struct State {
    lean::SlowNoise wow, flutter, lvl;
    float wowPrev;
    float phase, held;   // the converter's clock, the value it holds
    float seam, seamPrev;   // LOOP ERR's place in the cycle, the last input
    float cyc;   // the oscillator's cycles per sample this block, at most 0.5
    float gain, gainStep;   // the level wobble
};

// BITS 1..15 and RATE 10..440 (hundreds of Hz) are on, the rest 0..1. sr: the sample rate.
inline void compile(Coef& c, int bits, int rate, float mix, float compand, float drift, float loopErr, float wow,
                    float sr) {
    c = Coef{};
    const bool crush = bits > 0 && bits < 16, down = rate > 0 && rate < 441, comp = compand > 0.0f;
    if (mix <= 0.0f || !(crush || down || comp || drift > 0.0f || wow > 0.0f || loopErr > 0.0f)) return;
    c.mix = mix;
    c.inc = down ? 100.0f * (float)rate / sr : 1.0f;
    c.levels = crush ? powf(2.0f, (float)bits - 1.0f) : comp ? 32768.0f : 0.0f;   // COMPAND alone quantises at 16 bits
    if (comp) {
        c.mu = 255.0f * compand;
        c.l2mu = log2f(1.0f + c.mu);
    }
    c.drift = drift;
    c.wow = wow;
    c.loop = loopErr * mix;
    c.conv = crush || down || comp;
    c.move = drift > 0.0f || wow > 0.0f;
    c.on = 1;
}

// At a fresh voice's start. `stamp`: the hit's.
inline void start(State& s, uint32_t stamp, float sr) {
    s = State{};
    const uint32_t sd = 0x13579BDFu + stamp * 2654435761u;
    s.wow.seed(sd, (int)(sr / 2.7f));
    s.flutter.seed(sd ^ 0x9E3779B9u, (int)(sr / 11.0f));
    s.lvl.seed(sd + 0x6D2B79F5u, (int)(sr / 1.3f));
    s.wowPrev = 0.7f * s.wow.at() + 0.3f * s.flutter.at();
    s.gain = 1.0f;
}

// Once a control block of n samples, before the pitch is read. Returns semitones.
inline float control(State& s, const Coef& c, int n, float sr) {
    if (!c.move) return 0.0f;
    const float wowNow = s.wow.advance(n);
    float st = 0.8f * c.wow * wowNow;
    const float mp = 0.7f * wowNow + 0.3f * s.flutter.advance(n);
    // a delay moving by d samples is a ratio
    st += 17.312340f * (-(0.0012f * sr) * c.drift * (mp - s.wowPrev) / (float)n);
    s.wowPrev = mp;
    const float g1 = 1.0f + 0.15f * c.drift * s.lvl.advance(n);
    s.gainStep = (g1 - s.gain) / (float)n;
    return st;
}

// One capture, out of line: it runs at RATE, not per sample. The curve and the rounding see the magnitude.
__attribute__((noinline)) inline float capture(float x, const Coef& c) {
    float a = fabsf(x);
    if (c.mu > 0.0f) a = lean::fastLog2(1.0f + c.mu * a) / c.l2mu;
    if (c.levels > 0.0f) a = (float)lrintf(a * c.levels) / c.levels;
    if (c.mu > 0.0f) a = (lean::fastExp2(a * c.l2mu) - 1.0f) / c.mu;
    return copysignf(a, x);
}

// The stage's share of a voice, in cost units, fitted under QEMU.
inline float cost(const Coef& c) {
    if (!c.on) return 0.0f;
    return (c.conv ? 0.15f + 0.25f * c.inc : 0.0f) + (c.mu > 0.0f ? 0.55f * c.inc : 0.0f) +
        (c.loop > 0.0f ? 0.06f : 0.0f) + (c.move ? 0.02f : 0.0f);
}

// m samples in place (m <= the control block), only when c.on. Out of line: a patch without GRIT doesn't carry it in
// render(), and the ITCM list has it apart.
__attribute__((noinline)) inline void block(State& s, const Coef& c, float* buf, int m) {
    if (c.loop > 0.0f) {
        const float inc = s.cyc, amt = c.loop;
        float seam = s.seam, prev = s.seamPrev;
        for (int j = 0; j < m; ++j) {
            const float x = buf[j];
            buf[j] = x + amt * seam * (prev - x);
            prev = x;
            seam += inc;
            if (seam >= 1.0f) seam -= 1.0f;
        }
        s.seam = seam;
        s.seamPrev = prev;
    }
    if (c.conv) {
        const float inc = c.inc, mix = c.mix;
        float ph = s.phase, held = s.held;
        for (int j = 0; j < m; ++j) {
            const float x = buf[j];
            ph += inc;
            if (ph >= 1.0f) {
                ph -= 1.0f;
                held = capture(x, c);
            }
            buf[j] = x + mix * (held - x);
        }
        s.phase = ph;
        s.held = held;
    }
    if (c.drift > 0.0f) {
        const float dg = s.gainStep;
        float g = s.gain;
        for (int j = 0; j < m; ++j) {
            buf[j] *= g;
            g += dg;
        }
        s.gain = g;
    }
}

}   // namespace grit
}   // namespace prism
}   // namespace engines
