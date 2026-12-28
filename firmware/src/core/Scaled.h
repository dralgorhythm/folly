#pragma once

// An integer that stands for so many 2^-kBits, as a float: one instruction on the M7, where a convert and a multiply
// are two. The same bits either way, as a power of two only moves the exponent.
#include <math.h>
#include <stdint.h>

namespace core {

#ifdef __ARM_ARCH_7EM__
template <int kBits>
inline float scaled(int32_t v) {
    float f;
    __asm("vmov %0, %1\n\tvcvt.f32.s32 %0, %0, %2" : "=t"(f) : "r"(v), "i"(kBits));
    return f;
}
template <int kBits>
inline float scaled(uint32_t v) {
    float f;
    __asm("vmov %0, %1\n\tvcvt.f32.u32 %0, %0, %2" : "=t"(f) : "r"(v), "i"(kBits));
    return f;
}
// The way back: x 2^kBits, cut toward zero. Past the integer's ends it stays at the end.
template <int kBits>
inline int32_t fixed(float x) {
    int32_t v;
    __asm("vcvt.s32.f32 %1, %1, %2\n\tvmov %0, %1" : "=r"(v), "+t"(x) : "i"(kBits));
    return v;
}
inline int32_t nearest(float x) {
    int32_t v;
    __asm("vcvtr.s32.f32 %1, %1\n\tvmov %0, %1" : "=r"(v), "+t"(x));
    return v;
}
inline int16_t to16(int32_t v) {
    __asm("ssat %0, #16, %0" : "+r"(v));
    return (int16_t)v;
}
#else
template <int kBits>
inline float scaled(int32_t v) {
    return (float)v * (1.0f / (float)(1ull << kBits));
}
template <int kBits>
inline float scaled(uint32_t v) {
    return (float)v * (1.0f / (float)(1ull << kBits));
}
inline int32_t held(double x) { return x >= 2147483647.0 ? INT32_MAX : x > -2147483648.0 ? (int32_t)x : INT32_MIN; }
template <int kBits>
inline int32_t fixed(float x) {
    return held((double)x * (double)(1ull << kBits));
}
inline int32_t nearest(float x) { return held(rintf(x)); }
inline int16_t to16(int32_t v) { return (int16_t)(v > INT16_MAX ? INT16_MAX : v < INT16_MIN ? INT16_MIN : v); }
#endif

}   // namespace core
