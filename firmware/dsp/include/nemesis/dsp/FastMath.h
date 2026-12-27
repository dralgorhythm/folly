#pragma once

// FIREFORK: a single-precision tan for the Cortex-M7, behind NEMESIS_DSP_FAST_MATH: the filters ask for one whenever a corner moves, and newlib's
// costs hundreds of cycles. Relative error <= 3e-7, by Taylor series with range reduction, so it is known and not fitted. Without the switch, and
// always when Real is double, it is std::tan.

#include <nemesis/dsp/Real.h>

#include <cmath>

namespace nemesis::dsp::fm
{
#if defined(NEMESIS_DSP_FAST_MATH) && defined(NEMESIS_DSP_FLOAT)

    // tan(x) for the filter prewarp: x in (0, pi/2) (negative x is mirrored). For x > pi/4 uses 1 / tan(pi/2 - x), so
    // sin and cos are only ever evaluated on [0, pi/4], where Taylor to x^9 / x^10 has error < 3e-8.
    inline float tan (float x) noexcept
    {
        const float ax = x < 0.0f ? -x : x;
        // pi/2 as hi + lo: a single float constant is off by 3.6e-8, which is 1e-6 relative once ax is within 0.03 of
        // the pole (the prewarp can reach 0.49 pi). ax is exact near pi/2 (Sterbenz), so hi - ax loses nothing.
        const float halfPiHi = 1.57079637050628662109375f;
        const float halfPiLo = -4.37113882e-8f;
        const bool flip = ax > 0.78539816340f;
        const float y = flip ? (halfPiHi - ax) + halfPiLo : ax;
        const float y2 = y * y;
        float s = 1.0f / 362880.0f;
        s = s * y2 - 1.0f / 5040.0f;
        s = s * y2 + 1.0f / 120.0f;
        s = s * y2 - 1.0f / 6.0f;
        s = s * y2 + 1.0f;
        s *= y;
        float c = -1.0f / 3628800.0f;
        c = c * y2 + 1.0f / 40320.0f;
        c = c * y2 - 1.0f / 720.0f;
        c = c * y2 + 1.0f / 24.0f;
        c = c * y2 - 0.5f;
        c = c * y2 + 1.0f;
        const float t = flip ? c / s : s / c;
        return x < 0.0f ? -t : t;
    }

#else

    inline Real tan (Real x) noexcept { return std::tan (x); }

#endif
}
