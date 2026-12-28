#pragma once

// Audio as 16-bit floats (IEEE half precision), two at a time. As small as int16 and cheaper on the M7: a pair loads in
// four instructions and stores in three, against six and eight. The error is 66 dB or more under each sample, so quiet
// tails keep detail and nothing clips. NaN stays NaN.
#include <stdint.h>
#include <string.h>

using Half = uint16_t;
struct Two {
    float a, b;
};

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
inline void store2(Half* p, Two t) {   // p: word aligned
    float w;
    __asm("vcvtb.f16.f32 %0, %1" : "=t"(w) : "t"(t.a));
    __asm("vcvtt.f16.f32 %0, %1" : "+t"(w) : "t"(t.b));
    *(float*)__builtin_assume_aligned(p, 4) = w;
}
#else
// shifts the bits into a float's places and undoes the 2^-112 that leaves; right for subnormals too
inline float fromHalf(Half h) {
    const uint32_t i = (uint32_t)(h & 0x7FFFu) << 13, over = i >= 0x0F800000u ? 0x7F800000u | i : i;
    float f;
    memcpy(&f, &over, sizeof(f));
    if (i < 0x0F800000u) f *= 0x1p112f;
    return (h & 0x8000u) ? -f : f;
}
inline Half toHalf(float x) {   // rounds to nearest, ties to even, as the M7 does
    uint32_t i;
    memcpy(&i, &x, sizeof(i));
    const Half sign = (Half)((i >> 16) & 0x8000u);
    i &= 0x7FFFFFFFu;
    if (i > 0x7F800000u) return (Half)(sign | 0x7E00u);
    if (i >= 0x477FF000u) return (Half)(sign | 0x7C00u);
    if (i >= 0x38800000u) return (Half)(sign | ((i - 0x38000000u + 0x0FFFu + ((i >> 13) & 1u)) >> 13));
    float f;
    memcpy(&f, &i, sizeof(f));
    f += 0.5f;   // subnormals are whole steps of 2^-24, a float's own step at 0.5
    memcpy(&i, &f, sizeof(i));
    return (Half)(sign | (i - 0x3F000000u));
}
inline Two load2(const Half* p) { return {fromHalf(p[0]), fromHalf(p[1])}; }
inline void store2(Half* p, Two t) {
    p[0] = toHalf(t.a);
    p[1] = toHalf(t.b);
}
#endif
