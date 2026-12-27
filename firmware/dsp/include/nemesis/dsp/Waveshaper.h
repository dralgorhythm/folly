#pragma once

#include <nemesis/dsp/Real.h>
#include <cmath>

namespace nemesis::dsp
{
    // A cubic soft clip with first-order ADAA (antiderivative anti-aliasing): f(x) = x − x³/3 for |x| < 1, ±2/3 beyond. Its output is the mean of
    // f between the last sample and this one, (F1(x) − F1(x1)) / (x − x1), which lowers the aliasing without oversampling.
    // Method: J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the Aliasing of Nonlinear Waveshaping Using Continuous-Time Convolution"
    // (DAFx-16), first-order case. From CATHODE (see THIRD_PARTY_NOTICES.md), changed here.
    class AdaaSoftClip
    {
    public:
        void reset() noexcept
        {
            x1_ = 0.0;
        }

        // Inline, no libm. Where x is close to x1 the quotient is ill-conditioned: the limit f((x + x1)/2) stands in.
        float processSample (float x) noexcept
        {
            const Real x0 = static_cast<Real> (x);
            Real y;
            // Closed forms for the usual cases, both inside the knee or both past it; the divided difference is left for the few that cross.
            if (std::fabs (x0) < 1.0 && std::fabs (x1_) < 1.0)
                y = (x0 + x1_) * (0.5 - (x0 * x0 + x1_ * x1_) * (1.0 / 12.0));
            else if (x0 >= 1.0 && x1_ >= 1.0)
                y = 2.0 / 3.0;
            else if (x0 <= -1.0 && x1_ <= -1.0)
                y = -2.0 / 3.0;
            else
            {
                const Real diff = x0 - x1_;
                if (diff > kEps || diff < -kEps)
                    y = (antiderivative1 (x0) - antiderivative1 (x1_)) / diff;
                else
                    y = shape (0.5 * (x0 + x1_));
            }

            x1_ = x0;
            return static_cast<float> (y);
        }

        // The clip itself, without the anti-aliasing.
        static Real shape (Real x) noexcept
        {
            if (x >= 1.0)
                return 2.0 / 3.0;
            if (x <= -1.0)
                return -2.0 / 3.0;
            return x - x * x * x * (1.0 / 3.0);
        }

        // F1, the antiderivative: F1(0) = 0.
        static Real antiderivative1 (Real x) noexcept
        {
            if (x >= 1.0)
                return x * (2.0 / 3.0) - 0.25;
            if (x <= -1.0)
                return -x * (2.0 / 3.0) - 0.25;
            const Real x2 = x * x;
            return x2 * 0.5 - x2 * x2 * (1.0 / 12.0);
        }

    private:
        // Below this |x − x1| the limit is used.
        static constexpr Real kEps = 1.0e-5;

        Real x1_ = 0.0; // the last input
    };
}
