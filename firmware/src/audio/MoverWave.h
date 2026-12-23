#ifndef __AUDIO_MOVERWAVE_H
#define __AUDIO_MOVERWAVE_H

// The waves a mover can play (W100): one LFO for every lane, engine and target. A mover is a source, a target and a DEPTH; this file is the
// source when it is a wave. It knows no lane, engine or knob: it turns a place in time into -1..1, or 0..1 for ONE WAY.
//
// Where the phase comes from is START:
//   WITH SONG   a pure function of the transport (or of the sample clock when RATE is in Hz): nothing is kept, so lanes at one rate stay together,
//               and a seek, a replay and an export all land on the same value
//   EACH NOTE   a run of its own from the note (WaveRun), one per voice where the target is the voice's
//   ONCE        the same, and it stops at the end of its first cycle
//   HOLD        WITH SONG, read when the lane is hit and kept until the next hit
// The random waves draw counted dice (core/Random.h) on the cycle's number, so a song replays the same.
//
// Header-only: it inlines into the instrument's interrupt code. No state outside WaveRun, no allocation, no library call.
#include <stdint.h>

#include "app/Mover.h"
#include "audio/Waves.h"
#include "core/Random.h"
#include "core/Tick.h"
#include "lean/LeanDsp.h"

namespace audio {

// A mover's wave, worked out when its knobs move.
struct WaveSet {
    Wave wave = Wave::Sine;
    WaveStart start = WaveStart::WithSong;
    bool oneWay = false;         // 0..1 in place of -1..1
    uint32_t cycleTicks = 0;     // a cycle's length in ticks; 0: RATE is in Hz
    float hz = 1.0f;
    float skew = 0.5f;           // 0..1. Where the wave turns: the top of a TRIANGLE, WIDTH on SQUARE, SMOOTH on RANDOM, how slowly a PLUCK falls
    float phase = 0.0f;          // 0..1, added to WITH SONG's place, and where a run begins
    float fadeSec = 0.0f;        // a run's rise from nothing
};

// A stored mover's wave (app/Mover.h).
inline WaveSet waveOf(const app::Mover& m) {
    WaveSet s;
    s.wave = (Wave)(m.source - app::MSRC_WAVE);
    s.start = m.start < kWaveStarts ? (WaveStart)m.start : WaveStart::WithSong;
    s.oneWay = s.wave == Wave::Pluck;
    s.cycleTicks = m.rate > 0 ? (uint32_t)m.rate : 0u;
    s.hz = m.rate < 0 ? (float)-m.rate * 0.01f : 1.0f;
    const float k = lean::fclamp((float)m.skew * 0.001f, -1.0f, 1.0f);
    s.skew = s.wave == Wave::Random ? (k > 0.0f ? k : 0.0f) : 0.5f + 0.5f * k;
    s.phase = m.phase < 1000 ? (float)m.phase * 0.001f : 0.0f;   // count-ok: thousandths
    s.fadeSec = (float)m.fade * 0.001f;
    return s;
}

// A place in a wave: how far into its cycle (0..1), and which cycle it is.
struct WavePlace { float p; uint32_t cycle; };

namespace wave_detail {
constexpr float kEdge = 0.02f;   // SKEW's ends: a side of the wave is never shorter than this
inline float die(uint32_t seed, uint32_t cycle) { return (float)(core::mix32(seed ^ cycle * 0x9e3779b9U) >> 16) * (2.0f / 65535.0f) - 1.0f; }
inline float ease(float x) { return x * x * (3.0f - 2.0f * x); }
inline float glide(uint32_t seed, uint32_t cycle, float p) {
    const float a = die(seed, cycle), b = die(seed, cycle + 1);
    return a + (b - a) * ease(p);
}
}  // namespace wave_detail

// The wave at a place, -1..1 (0..1 for ONE WAY). `seed`: the mover's own dice.
inline float waveAt(const WaveSet& s, WavePlace at, uint32_t seed) {
    using namespace wave_detail;
    const float p = at.p, k = lean::fclamp(s.skew, kEdge, 1.0f - kEdge);
    float w = 0.0f;
    switch (s.wave) {
        case Wave::Sine: {   // each half of the wave stretched to its side of SKEW
            const float q = p < k ? 0.5f * p / k : 0.5f + 0.5f * (p - k) / (1.0f - k);
            w = lean::fastSinCycles(q);
            break;
        }
        case Wave::Triangle: w = p < k ? 2.0f * p / k - 1.0f : 1.0f - 2.0f * (p - k) / (1.0f - k); break;
        case Wave::Saw: {    // falls; SKEW bends the fall
            const float d = 1.0f - p;
            w = 2.0f * (d + (2.0f * k - 1.0f) * d * p) - 1.0f;
            break;
        }
        case Wave::Square: w = p < k ? 1.0f : -1.0f; break;
        case Wave::Pluck: w = 2.0f * lean::fastExp2(-p * (12.0f - 10.0f * k)) - 1.0f; break;
        case Wave::Random: {   // a new value each cycle, reached over the first SMOOTH of it
            const float to = die(seed, at.cycle);
            const float sm = s.skew;
            w = to;
            if (p < sm) { const float from = die(seed, at.cycle - 1); w = from + (to - from) * ease(p / sm); }
            break;
        }
        case Wave::Wander: {   // two slow glides whose cycles never line up
            constexpr uint32_t kSlow = 1640531527u;   // 0.381966 of the first one's rate, in 32 bits, so it never loses its place
            const uint64_t q = (uint64_t)at.cycle * kSlow + (uint32_t)(p * (float)kSlow);
            w = 0.4f * glide(seed, at.cycle, p) + 0.6f * glide(~seed, (uint32_t)(q >> 32), (float)(uint32_t)q * (1.0f / 4294967296.0f));
            break;
        }
    }
    return s.oneWay ? 0.5f * w + 0.5f : w;
}

// WITH SONG: the place at a transport tick and the part of a tick after it. In Hz the sample clock stands in for the transport.
inline WavePlace songPlace(const WaveSet& s, core::Tick tick, float part, uint32_t sample, float invRate) {
    if (s.cycleTicks) {
        const uint32_t n = tick / s.cycleTicks;
        float p = ((float)(tick - n * s.cycleTicks) + part) / (float)s.cycleTicks + s.phase;
        const uint32_t over = p >= 1.0f ? 1u : 0u;
        p -= (float)over;
        return {p < 1.0f ? p : 0.0f, n + over};
    }
    const double c = (double)sample * (double)(s.hz * invRate) + (double)s.phase;
    const uint32_t n = (uint32_t)c;
    const float p = (float)(c - (double)n);
    return {p < 1.0f ? p : 0.0f, n};
}

// A run from a note: its own place, and the FADE.
struct WaveRun {
    float at = 0.0f;       // the place in the cycle
    float up = 0.0f;       // FADE so far, 0..1
    uint32_t cycle = 0;
    bool done = false;     // ONCE has reached its end

    void begin(const WaveSet& s, uint32_t firstCycle) {
        at = s.phase < 1.0f ? s.phase : 0.0f;
        up = s.fadeSec > 0.0f ? 0.0f : 1.0f;
        cycle = firstCycle;
        done = false;
    }
    WavePlace place() const { return {at, cycle}; }
    // `seconds` later. `ticksPerSecond`: the tempo, which a RATE in beats follows.
    void advance(const WaveSet& s, float seconds, float ticksPerSecond) {
        if (up < 1.0f) { up += seconds / s.fadeSec; if (up > 1.0f) up = 1.0f; }
        if (done) return;
        at += seconds * (s.cycleTicks ? ticksPerSecond / (float)s.cycleTicks : s.hz);
        if (at < 1.0f) return;
        if (s.start == WaveStart::Once) { at = lastPlace(); done = true; return; }
        const uint32_t n = (uint32_t)at;   // more than one only when a cycle is shorter than a block
        at -= (float)n;
        cycle += n;
    }
    static constexpr float lastPlace() { return 0.999999f; }
};

}  // namespace audio

#endif
