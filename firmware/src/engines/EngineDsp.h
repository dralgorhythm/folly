// Small pieces the engines share. Inline only, so each engine keeps its own .cpp and its own inlining.
#pragma once
#include <math.h>
#include <stdint.h>

namespace engines {
namespace dsp {

constexpr float kLn1e3 = -6.907755f;   // ln(1e-3): -60 dB
// Where a voice's tail ends: its envelope under -60 dB of its peak, as in tail() and the kernel bounds. A step of
// 1/1000 of the voice's level is under the mix's own noise, so there is no end fade.
constexpr float kTailEnd = 1e-3f;

// How loud a hit is: velocity squared, the same for every engine and the sampler, so a groove keeps its accents when a
// lane changes engine. An accent (124) is 3.7 dB over a normal hit (100), a ghost note (56) 10 dB under. What a hit
// does to the tone reads hardOf.
constexpr float velGain(float vel) { return vel * vel * (1.0f / (127.0f * 100.0f)); }
constexpr float hardOf(float vel) { return vel * (1.0f / 127.0f); }

// What a voice's level() reads (C3): its loudest sample over the last one to two buckets of kBucket samples (23-46 ms,
// longer than the lowest note's period, so a low pluck never reads as silent between pulses). The engine passes each
// segment's peak. Until the first bucket has filled it reads at least its velocity: a new note is never taken for a
// quiet one. All-zero bytes read 0.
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
    // For a voice with an attack stage: until it is over, at least its velocity (a slow pad is on its way up, not
    // quiet).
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
inline float white(uint32_t& s) { return (float)(int32_t)xorshift(s) * (1.0f / 2147483648.0f); }   // [-1, 1)
// Per-lane noise, the same on every hit of that lane. `part` tells apart two noise streams of one lane (Drum's two
// layers).
inline uint32_t laneSeed(uint8_t lane, int part) {
    uint32_t h = (uint32_t)(lane + 1) * 0x9E3779B9u + (uint32_t)part * 0x85EBCA6Bu;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    return h ? h : 1u;
}
// sin(2 pi p) for p within +-2^22 cycles (error 1e-7, lean::fastSinCycles' coefficients). No branch: on the M7 a
// data-dependent one per sample costs more than the polynomial. The wrap needs the FPU's default mode, round to
// nearest.
inline float sinCycles(float p) {
    constexpr float kRound = 12582912.0f;   // 1.5 * 2^23: x + kRound - kRound rounds x to the nearest integer
    const float x = p - ((p + kRound) - kRound);   // [-0.5, 0.5]
    const float a = fabsf(x);
    const float b = 0.25f - fabsf(a - 0.25f);   // [0, 0.25]: sin(2 pi a) is symmetric about a = 0.25
    const float b2 = b * b;
    const float s =
        b * (6.28318529f + b2 * (-41.3416850f + b2 * (81.6027660f + b2 * (-76.5878660f + b2 * 39.8098860f))));
    return copysignf(s, x);
}
// A 32-bit phase accumulator (a full turn is 2^32) as signed cycles in [-0.5, 0.5): exact to 24 bits, one signed
// convert.
inline float cyclesOf(uint32_t ph) { return (float)(int32_t)ph * (1.0f / 4294967296.0f); }

// a b + c, fused where the machine does that. For c a product too: a compiler left to itself fuses either one, not
// always the same at a block's end as inside it, so where the host cuts a block would move a sample.
inline float mulAdd(float a, float b, float c) {
#ifdef __FP_FAST_FMAF
    return __builtin_fmaf(a, b, c);
#else
    return a * b + c;
#endif
}

// A value as its knob could hold it. The host bounds none (Engine.h, compile): an engine must read through this each
// value that, out of range, would unsettle a filter, read a table from outside or run a loop without end.
template <class Def>
inline int16_t held(const Def& d, int16_t v) {
    return v < d.lo ? d.lo : v > d.hi ? d.hi : v;
}
// TUNE and every pitch-like value: tenths of a MIDI semitone (690 = A4, 440 Hz) to Hz. compile() only.
inline float hzOfTune(int16_t t) { return 440.0f * powf(2.0f, ((float)t * 0.1f - 69.0f) / 12.0f); }

}   // namespace dsp
}   // namespace engines
