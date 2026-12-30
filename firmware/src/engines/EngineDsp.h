// Shared pieces, inline only, so each engine keeps its own .cpp and its own inlining.
#pragma once
#include <math.h>
#include <stdint.h>

#include "core/Scaled.h"

namespace engines {
namespace dsp {

constexpr float kLn1e3 = -6.907755f, kLog2Of1e3 = -9.96578428f;   // -60 dB
constexpr float kDeclickMs = 1.5f;   // a re-strike's or a stolen voice's fade-out
// A voice's tail ends when its envelope is 60 dB under its peak, as in tail(). That step is under the mix's own noise,
// so there is no end fade.
constexpr float kTailEnd = 1e-3f;

// How loud a hit is: velocity squared, the same for every engine and the sampler, so a groove keeps its accents when a
// lane changes engine. For what a hit does to the tone, use hardOf.
constexpr float velGain(float vel) { return vel * vel * (1.0f / (127.0f * 100.0f)); }
constexpr float hardOf(float vel) { return vel * (1.0f / 127.0f); }

// What a voice's level() reads (C3): its loudest sample over the last one to two buckets (23-46 ms, longer than the
// lowest note's period, so a low pluck never reads as silent between pulses). The engine passes each segment's peak.
// Until the first bucket has filled it reads at least its velocity. All-zero bytes read 0.
struct Level {
    static constexpr int32_t kBucket = 1024;
    float cur, prev;
    int32_t seen;
    uint8_t full;
    void add(float peak, int n) {
        if (peak > cur) cur = peak;
        if ((seen += n) >= kBucket) {
            prev = cur;
            cur = 0.0f;
            seen = 0;
            full = 1;
        }
    }
    float value(float vel) const {
        const float v = cur > prev ? cur : prev;
        return !full && v < vel ? vel : v;
    }
    // Until the attack is over, at least the velocity: a slow pad still rising isn't quiet.
    float rising(bool attack, float vel) const {
        const float v = value(vel);
        return attack && v < vel ? vel : v;
    }
};

inline uint32_t xorshift(uint32_t& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}
inline float white(uint32_t& s) { return core::scaled<31>((int32_t)xorshift(s)); }   // [-1, 1)
// Per-lane noise, the same on every hit of that lane. `part` tells apart two noise streams of one lane (Drum's two
// layers).
inline uint32_t laneSeed(uint8_t lane, int part) {
    uint32_t h = (uint32_t)(lane + 1) * 0x9E3779B9u + (uint32_t)part * 0x85EBCA6Bu;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    return h ? h : 1u;
}
// sin(2 pi p) for p within +-2^22 cycles (error 1e-7). No branch: on the M7 a data-dependent one costs more than the
// polynomial. The wrap needs the FPU's default mode, round to nearest.
inline float sinCycles(float p) {
    constexpr float kRound = 12582912.0f;   // 1.5 * 2^23: adding and taking it off rounds
    const float x = p - ((p + kRound) - kRound);   // [-0.5, 0.5]
    const float a = fabsf(x);
    const float b = 0.25f - fabsf(a - 0.25f);   // [0, 0.25]
    const float b2 = b * b;
    const float s =
        b * (6.28318529f + b2 * (-41.3416850f + b2 * (81.6027660f + b2 * (-76.5878660f + b2 * 39.8098860f))));
    return copysignf(s, x);
}
// A 32-bit phase accumulator (a full turn is 2^32) as signed cycles in [-0.5, 0.5): exact to 24 bits, one signed
// convert.
inline float cyclesOf(uint32_t ph) { return core::scaled<32>((int32_t)ph); }

// a b + c, fused where the machine does that. Also when c is a product: a compiler left to itself may fuse differently
// at a block's end, and where the host cuts a block would move a sample.
inline float mulAdd(float a, float b, float c) {
#ifdef __FP_FAST_FMAF
    return __builtin_fmaf(a, b, c);
#else
    return a * b + c;
#endif
}

// A value held to its knob's range. The host bounds none (Engine.h, compile): an engine must read through this each
// value that, out of range, would unsettle a filter, read a table from outside or run a loop without end.
template <class Def>
inline int16_t held(const Def& d, int16_t v) {
    return v < d.lo ? d.lo : v > d.hi ? d.hi : v;
}
// EngineDesc::needs for an envelope: with SUSTAIN at 0 the sound is over by itself and RELEASE has nothing to end; at
// 100% it never falls and DECAY has nowhere to go.
inline const char* releaseNeeds(int sustain) { return sustain <= 0 ? "SUSTAIN" : nullptr; }
inline const char* decayNeeds(int sustain) { return sustain >= 1000 ? "LESS SUSTAIN" : nullptr; }
// Tenths of a MIDI semitone (690 = A4, 440 Hz) to Hz. compile() only.
inline float hzOfTune(int16_t t) { return 440.0f * powf(2.0f, ((float)t * 0.1f - 69.0f) / 12.0f); }

}   // namespace dsp
}   // namespace engines
