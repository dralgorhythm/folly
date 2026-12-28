#ifndef __AUDIO_MOVERWAVE_H
#define __AUDIO_MOVERWAVE_H

// A mover's waves, knowing no lane, engine or knob: a place in time into -1..1 (0..1 for ONE WAY). START says where the
// phase comes from:
// WITH SONG   a pure function of the transport (the sample clock when RATE is in Hz): lanes at one rate stay together;
//             seek, replay and export agree
// EACH NOTE   its own run from the note (WaveRun)
// ONCE        the same, for one cycle
// HOLD        WITH SONG, read at the lane's hit
// The random waves draw dice on the cycle's number, so a song replays the same.
// Header-only, to inline into the instrument's interrupt code: no allocation, no library call.
#include <stdint.h>

#include "app/Mover.h"
#include "audio/Waves.h"
#include "core/Random.h"
#include "core/Tick.h"
#include "lean/LeanDsp.h"

namespace audio {

struct WaveSet {
    Wave wave = Wave::Sine;
    WaveStart start = WaveStart::WithSong;
    bool oneWay = false;   // 0..1 in place of -1..1
    uint32_t cycleTicks = 0;   // a cycle's length in ticks; 0: RATE is in Hz
    float hz = 1.0f;
    float skew = 0.5f;   // 0..1: a TRIANGLE's top, SQUARE's WIDTH, RANDOM's SMOOTH, how slowly a PLUCK falls
    float phase = 0.0f;   // 0..1, added to WITH SONG's place; where a run begins
    float fadeSec = 0.0f;
};

inline WaveSet waveOf(const app::Mover& m) {
    WaveSet s;
    s.wave = (Wave)(m.source - app::MSRC_WAVE);
    s.start = m.start < kWaveStarts ? (WaveStart)m.start : WaveStart::WithSong;
    s.oneWay = s.wave == Wave::Pluck;
    s.cycleTicks = m.rate > 0 ? (uint32_t)m.rate : 0u;
    s.hz = m.rate < 0 ? (float)-m.rate * 0.01f : 1.0f;
    const float k = lean::fclamp((float)m.skew * 0.001f, -1.0f, 1.0f);
    s.skew = s.wave == Wave::Random ? (k > 0.0f ? k : 0.0f) : 0.5f + 0.5f * k;
    s.phase = m.phase < 1000 ? (float)m.phase * 0.001f : 0.0f;
    s.fadeSec = (float)m.fade * 0.001f;
    return s;
}

// How far into its cycle (0..1), and which cycle.
struct WavePlace {
    float p;
    uint32_t cycle;
};

namespace wave_detail {
constexpr float kEdge = 0.02f;   // the shortest a side of the wave gets at SKEW's ends
inline float die(uint32_t seed, uint32_t cycle) {
    return (float)(core::mix32(seed ^ cycle * 0x9e3779b9U) >> 16) * (2.0f / 65535.0f) - 1.0f;
}
inline float ease(float x) { return x * x * (3.0f - 2.0f * x); }
inline float glide(uint32_t seed, uint32_t cycle, float p) {
    const float a = die(seed, cycle), b = die(seed, cycle + 1);
    return a + (b - a) * ease(p);
}
}   // namespace wave_detail

// -1..1 (0..1 for ONE WAY). `seed`: the mover's own dice.
inline float waveAt(const WaveSet& s, WavePlace at, uint32_t seed) {
    using namespace wave_detail;
    const float p = at.p, k = lean::fclamp(s.skew, kEdge, 1.0f - kEdge);
    float w = 0.0f;
    switch (s.wave) {
        case Wave::Sine: {
            const float q = p < k ? 0.5f * p / k : 0.5f + 0.5f * (p - k) / (1.0f - k);
            w = lean::fastSinCycles(q);
            break;
        }
        case Wave::Triangle: w = p < k ? 2.0f * p / k - 1.0f : 1.0f - 2.0f * (p - k) / (1.0f - k); break;
        case Wave::Saw: {   // falls; SKEW bends the fall
            const float d = 1.0f - p;
            w = 2.0f * (d + (2.0f * k - 1.0f) * d * p) - 1.0f;
            break;
        }
        case Wave::Square: w = p < k ? 1.0f : -1.0f; break;
        case Wave::Pluck: w = 2.0f * lean::fastExp2(-p * (12.0f - 10.0f * k)) - 1.0f; break;
        case Wave::Random: {   // reached over its first SMOOTH
            const float to = die(seed, at.cycle);
            const float sm = s.skew;
            w = to;
            if (p < sm) {
                const float from = die(seed, at.cycle - 1);
                w = from + (to - from) * ease(p / sm);
            }
            break;
        }
        case Wave::Wander: {   // two glides whose cycles never line up
            // 0.381966 of the first one's rate, in 32 bits so that it never drifts
            constexpr uint32_t kSlow = 1640531527u;
            const uint64_t q = (uint64_t)at.cycle * kSlow + (uint32_t)(p * (float)kSlow);
            w = 0.4f * glide(seed, at.cycle, p) +
                0.6f * glide(~seed, (uint32_t)(q >> 32), (float)(uint32_t)q * (1.0f / 4294967296.0f));
            break;
        }
    }
    return s.oneWay ? 0.5f * w + 0.5f : w;
}

// WITH SONG. `part`: of a tick, after `tick`. A RATE in Hz goes by the sample clock.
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

struct WaveRun {
    float at = 0.0f;
    float up = 0.0f;
    uint32_t cycle = 0;
    bool done = false;   // ONCE has reached its end

    void begin(const WaveSet& s, uint32_t firstCycle) {
        at = s.phase < 1.0f ? s.phase : 0.0f;
        up = s.fadeSec > 0.0f ? 0.0f : 1.0f;
        cycle = firstCycle;
        done = false;
    }
    WavePlace place() const { return {at, cycle}; }
    // `seconds` later. `ticksPerSecond`: the tempo, for a RATE in beats.
    void advance(const WaveSet& s, float seconds, float ticksPerSecond) {
        if (up < 1.0f) {
            up += seconds / s.fadeSec;
            if (up > 1.0f) up = 1.0f;
        }
        if (done) return;
        at += seconds * (s.cycleTicks ? ticksPerSecond / (float)s.cycleTicks : s.hz);
        if (at < 1.0f) return;
        if (s.start == WaveStart::Once) {
            at = lastPlace();
            done = true;
            return;
        }
        const uint32_t n = (uint32_t)at;   // over one only when a cycle is shorter than a block
        at -= (float)n;
        cycle += n;
    }
    static constexpr float lastPlace() { return 0.999999f; }
};

}   // namespace audio

#endif
