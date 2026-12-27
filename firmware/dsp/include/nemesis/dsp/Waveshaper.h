#pragma once

#include <nemesis/dsp/Real.h>
#include <cmath>

namespace nemesis::dsp
{
    // First-order ADAA (antiderivative anti-aliasing) cubic soft-clip waveshaper — the
    // shared drive/saturation §0.3 nonlinearity (drive.md §0.2-0.3). A memoryless
    // waveshaper folds the harmonics it generates back as inharmonic aliasing; ADAA
    // replaces the point evaluation f(x) with the average of f over the sample interval,
    // i.e. the divided difference of its antiderivative F1 — a built-in low-pass on the
    // generated harmonics that drops the alias floor without oversampling. This is the
    // keystone (cleanpath_build_plan W1a): consumers can drop the OS factor because the
    // primitive carries the floor. RT-safe, deterministic, no JUCE, no allocation, no libm
    // in the hot path (the curve and its antiderivative are pure polynomials/lines).
    //
    // Method: S. Parker, V. Zavalishin, E. Le Bivic, "Reducing the Aliasing of Nonlinear
    // Waveshaping Using Continuous-Time Convolution" (DAFx-16), first-order case.
    //
    // Curve: cubic soft clip  f(x) = x - x^3/3 for |x| < 1, clamped to +-2/3 beyond — an
    // odd (DC-free) polynomial with a C1 knee; the constant clamp region is where high
    // harmonics (hence aliasing) are generated.
    class AdaaSoftClip
    {
    public:
        // Clears the one-sample memory (x[n-1]). Call before
        // use; there is no sample-rate state (ADAA works in the sample domain).
        void reset() noexcept
        {
            x1_ = 0.0;
        }

        // Processes one sample. Hot path: inline, pure arithmetic (no libm) so it inlines
        // into callers. When x is far from x[n-1] the output is the divided difference of
        // F1; when x ~= x[n-1] that quotient is ill-conditioned, so fall back to the
        // l'Hopital limit f((x + x1)/2). Computed in double, emitted as float.
        float processSample (float x) noexcept
        {
            const Real x0 = static_cast<Real> (x);
            Real y;
            // FIREFORK N2: the closed form inside the knee, and the flat where both samples stand past it: the divided difference is
            // left for the few that cross (#1384)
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

        // Memoryless cubic soft clip f(x). Exposed for reuse and for tests to build the
        // naive (aliasing) reference the ADAA path is measured against.
        static Real shape (Real x) noexcept
        {
            if (x >= 1.0)
                return 2.0 / 3.0;
            if (x <= -1.0)
                return -2.0 / 3.0;
            return x - x * x * x * (1.0 / 3.0); // FIREFORK N2
        }

        // First antiderivative F1 of the cubic soft clip (F1(0) = 0), the integral the
        // ADAA divided difference draws on. Even function (f is odd).
        static Real antiderivative1 (Real x) noexcept
        {
            // FIREFORK N2
            if (x >= 1.0)
                return x * (2.0 / 3.0) - 0.25;
            if (x <= -1.0)
                return -x * (2.0 / 3.0) - 0.25;
            const Real x2 = x * x;
            return x2 * 0.5 - x2 * x2 * (1.0 / 12.0);
        }

    private:
        // Divided-difference ill-conditioning guard: below this |x - x1| we take the
        // analytic midpoint limit instead of dividing by a near-zero denominator.
        static constexpr Real kEps = 1.0e-5;

        Real x1_ = 0.0; // previous input x[n-1]
    };
}
