// Small pieces two or more engines share (Drum, Metal, FM): the per-lane noise, the TUNE curve, the -60 dB constant. Inline only, so each engine
// keeps its own .cpp and its own inlining (one .cpp per unit).
#pragma once
#include <math.h>
#include <stdint.h>

namespace engines {
namespace dsp {

constexpr float kLn1e3 = -6.907755f;   // ln(1e-3): -60 dB
// Where a voice's tail ends: its envelope under -60 dB of its peak, the tail's own definition (tail(), the kernel bounds). The engines rendered
// on to -70 or -80 dB, which measured 8.5% of all synth voice-samples across the twelve Starters (W13 A, perf audit 2026-12-21). The cut is
// a step of 1/1000 of the voice's level, under the mix's own noise of tails and effects; no end fade.
constexpr float kTailEnd = 1e-3f;

// How loud a hit is: the square of its velocity, the same for every engine and the sampler, so a groove keeps its accents when a lane changes engine.
// A normal hit (100) sits where a straight line put it, so no preset's loudness moved; an accent (124) is 3.7 dB over it and a ghost note (56)
// 10 dB under, twice the straight line's gaps, which could hardly be heard (audit 2026-12-22). What a hit does to the tone reads hardOf.
constexpr float velGain(float vel) { return vel * vel * (1.0f / (127.0f * 100.0f)); }
constexpr float hardOf(float vel) { return vel * (1.0f / 127.0f); }

// What a voice's level() reads (C3, W13 B): the loudest sample it rendered over the last one to two buckets of kBucket samples (23-46 ms,
// longer than the lowest note's period, about 22 Hz, so a low pluck's pulse never reads as silence between its passes). The engine passes each segment's peak (a max per sample in
// the loop that writes the output); level() is a load. Before the first bucket has filled, a voice reads at least its velocity: a new note
// is never taken for a quiet one. All-zero bytes read 0.
struct Level {
    static constexpr int32_t kBucket = 1024;
    float cur, prev;
    int32_t seen;
    uint8_t full;
    void add(float peak, int n) {
        if (peak > cur) cur = peak;
        if ((seen += n) >= kBucket) { prev = cur; cur = 0.0f; seen = 0; full = 1; }
    }
    float value(float vel) const {
        const float v = cur > prev ? cur : prev;
        return !full && v < vel ? vel : v;
    }
    // The same for a voice with an attack stage: until it is over, the voice reads at least its velocity (a slow pad is on its way up, not quiet).
    float rising(bool attack, float vel) const { const float v = value(vel); return attack && v < vel ? vel : v; }
};

inline uint32_t xorshift(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
inline float white(uint32_t& s) { return (float)(int32_t)xorshift(s) * (1.0f / 2147483648.0f); }   // [-1, 1)
// Per-lane noise, the same on every hit of that lane (the default: analog-style per-hit variation is a later option
// across engines, design L22). `part` tells apart two noise streams of one lane (Drum's two layers).
inline uint32_t laneSeed(uint8_t lane, int part) {
    uint32_t h = (uint32_t)(lane + 1) * 0x9E3779B9u + (uint32_t)part * 0x85EBCA6Bu;
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15;
    return h ? h : 1u;
}
// TUNE and every pitch-like value: tenths of a MIDI semitone (690 = A4, 440 Hz) to Hz. compile() only.
// sin(2 pi p) with no branch, for p within +-2^22 cycles (error 1e-7, the coefficients of lean::fastSinCycles, Drum's sine). An operator's
// phase plus its modulation lands anywhere, and on the M7 a data-dependent branch per sample costs more than the polynomial: the wrap is the
// round-to-nearest of the float add (the FPU's default mode), the quarter-wave fold is two fabs and the sign is copied back.
inline float sinCycles(float p) {
    constexpr float kRound = 12582912.0f;            // 1.5 * 2^23: x + kRound - kRound rounds x to the nearest integer
    const float x = p - ((p + kRound) - kRound);     // [-0.5, 0.5]
    const float a = fabsf(x);
    const float b = 0.25f - fabsf(a - 0.25f);        // [0, 0.25]: sin(2 pi a) is symmetric about a = 0.25
    const float b2 = b * b;
    const float s = b * (6.28318529f + b2 * (-41.3416850f + b2 * (81.6027660f + b2 * (-76.5878660f + b2 * 39.8098860f))));
    return copysignf(s, x);
}
// A 32-bit phase accumulator (a full turn is 2^32) as signed cycles in [-0.5, 0.5): exact to 24 bits, one signed convert.
inline float cyclesOf(uint32_t ph) { return (float)(int32_t)ph * (1.0f / 4294967296.0f); }

// a b + c, fused where the machine does that. For c a product too: left to itself a compiler fuses either one, and not always the same one at a
// block's end as inside it, so where the host cuts a block would move a sample.
inline float mulAdd(float a, float b, float c) {
#ifdef __FP_FAST_FMAF
    return __builtin_fmaf(a, b, c);
#else
    return a * b + c;
#endif
}

// A value as its knob could hold it. An engine reads through this each value that, outside its range, would make a filter that never settles (and a sample
// that is no number), read a table from outside or run a loop without end. The song's reader and the knobs keep values in range; a write the audio interrupt
// got into does not, and tests/audio/test_engine_lanes.cpp gives every engine there is any int16 in every parameter (the add-a-kernel skill).
template <class Def> inline int16_t held(const Def& d, int16_t v) { return v < d.lo ? d.lo : v > d.hi ? d.hi : v; }
inline float hzOfTune(int16_t t) { return 440.0f * powf(2.0f, ((float)t * 0.1f - 69.0f) / 12.0f); }

}  // namespace dsp
}  // namespace engines
