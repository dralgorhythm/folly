#pragma once

// Audio kept as 16-bit floats (IEEE half precision), two at a time. In a delay line it takes the room of int16 and less work: the M7 fetches and converts a
// pair in four instructions and puts one away in three, where int16 takes six and eight. The error follows the sound, 66 dB under each sample or more, so
// a quiet tail keeps its detail and nothing clips. What is not a number stays so.
#include <stdint.h>
#include <string.h>

using Half = uint16_t;
struct Two { float a, b; };

#ifdef __ARM_ARCH_7EM__
inline Two load2(const Half* p) {
    float w;
    uint32_t i;
    memcpy(&i, p, sizeof(i));
    memcpy(&w, &i, sizeof(w));
    Two t;
    __asm("vcvtb.f32.f16 %0, %1" : "=t"(t.a) : "t"(w));
    __asm("vcvtt.f32.f16 %0, %1" : "=t"(t.b) : "t"(w));
    return t;
}
inline void store2(Half* p, Two t) {   // p: on a whole word
    float w;
    __asm("vcvtb.f16.f32 %0, %1" : "=t"(w) : "t"(t.a));
    __asm("vcvtt.f16.f32 %0, %1" : "+t"(w) : "t"(t.b));
    *(float*)__builtin_assume_aligned(p, 4) = w;
}
#else
inline float fromHalf(Half h) {   // the bits moved to a float's places, and its 2^-112 taken back out: right for the smallest too
    const uint32_t i = (uint32_t)(h & 0x7FFFu) << 13, over = i >= 0x0F800000u ? 0x7F800000u | i : i;
    float f;
    memcpy(&f, &over, sizeof(f));
    if (i < 0x0F800000u) f *= 0x1p112f;
    return (h & 0x8000u) ? -f : f;
}
inline Half toHalf(float x) {   // to the nearest, to the even one of two as near: as the M7 does
    uint32_t i;
    memcpy(&i, &x, sizeof(i));
    const Half sign = (Half)((i >> 16) & 0x8000u);
    i &= 0x7FFFFFFFu;
    if (i > 0x7F800000u) return (Half)(sign | 0x7E00u);
    if (i >= 0x477FF000u) return (Half)(sign | 0x7C00u);
    if (i >= 0x38800000u) return (Half)(sign | ((i - 0x38000000u + 0x0FFFu + ((i >> 13) & 1u)) >> 13));
    float f;
    memcpy(&f, &i, sizeof(f));
    f += 0.5f;   // (the smallest are whole steps of 2^-24, which is a float's own step at a half)
    memcpy(&i, &f, sizeof(i));
    return (Half)(sign | (i - 0x3F000000u));
}
inline Two load2(const Half* p) { return {fromHalf(p[0]), fromHalf(p[1])}; }
inline void store2(Half* p, Two t) { p[0] = toHalf(t.a); p[1] = toHalf(t.b); }
#endif
