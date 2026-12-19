// Small pieces two or more engines share (Drum, Metal): the per-lane noise, the TUNE curve, the -60 dB constant. Inline only, so each engine
// keeps its own .cpp and its own inlining (one .cpp per unit).
#pragma once
#include <math.h>
#include <stdint.h>

namespace engines {
namespace dsp {

constexpr float kLn1e3 = -6.907755f;   // ln(1e-3): -60 dB

inline uint32_t xorshift(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
inline float white(uint32_t& s) { return (float)(int32_t)xorshift(s) * (1.0f / 2147483648.0f); }   // [-1, 1)
// Per-lane noise, the same on every hit of that lane (the default: Jordan 2026-12-19 wants analog-style per-hit variation as a later option
// across engines, design L22). `part` tells apart two noise streams of one lane (Drum's two layers).
inline uint32_t laneSeed(uint8_t lane, int part) {
    uint32_t h = (uint32_t)(lane + 1) * 0x9E3779B9u + (uint32_t)part * 0x85EBCA6Bu;
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15;
    return h ? h : 1u;
}
// TUNE and every pitch-like value: tenths of a MIDI semitone (690 = A4, 440 Hz) to Hz. compile() only.
inline float hzOfTune(int16_t t) { return 440.0f * powf(2.0f, ((float)t * 0.1f - 69.0f) / 12.0f); }

}  // namespace dsp
}  // namespace engines
