#pragma once

// An integer that stands for so many 2^-kBits, as a float: one instruction on the M7, where a convert and a multiply
// are two. The same bits either way, as a power of two only moves the exponent.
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
#else
template <int kBits>
inline float scaled(int32_t v) {
    return (float)v * (1.0f / (float)(1ull << kBits));
}
template <int kBits>
inline float scaled(uint32_t v) {
    return (float)v * (1.0f / (float)(1ull << kBits));
}
#endif

}   // namespace core
