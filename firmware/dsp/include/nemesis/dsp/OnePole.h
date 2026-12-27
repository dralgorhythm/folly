#pragma once

#include <nemesis/dsp/Real.h>
#include <cmath>

namespace nemesis::dsp
{
    // A one-pole low-pass, and the high-pass left over: hp(x) = x − lp(x) in the same frame. Call one or the other per sample: both step it.
    // setCutoff() is control rate (an `exp`).
    struct OnePole
    {
        // a = 1 − exp(−2π·fc/fs), held to [0, 1]. A corner or rate <= 0 gives 0: a silent low-pass, a transparent high-pass.
        // The corner is not clamped under Nyquist: the caller does that.
        void setCutoff (Real hz, Real fs) noexcept
        {
            constexpr Real kTwoPi = 6.283185307179586;
            if (hz <= 0.0 || fs <= 0.0)
            {
                a_ = 0.0;
                return;
            }
            const Real a = 1.0 - std::exp (-kTwoPi * hz / fs);
            a_ = a < 0.0 ? 0.0 : (a > 1.0 ? 1.0 : a);
        }
        void reset() noexcept { z_ = 0.0; }

        [[nodiscard]] float lp (float x) noexcept
        {
            z_ += a_ * (static_cast<Real> (x) - z_);
            return static_cast<float> (z_);
        }
        [[nodiscard]] float hp (float x) noexcept { return x - lp (x); }

        Real a_ = 1.0;
        Real z_ = 0.0;
    };
}
