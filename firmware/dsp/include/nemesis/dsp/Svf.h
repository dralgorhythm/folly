#include <nemesis/dsp/Real.h>
#pragma once

namespace nemesis::dsp
{
    // A linear state-variable filter, TPT (zero-delay feedback): low, band, high and notch from one frame, exact cutoff under fast modulation.
    // Topology: Zavalishin, "The Art of VA Filter Design". Coefficients after A. Simper (Cytomic), "Solving the continuous SVF equations using
    // trapezoidal integration". From CATHODE (see THIRD_PARTY_NOTICES.md), changed here.
    class TptSvf
    {
    public:
        struct Outputs
        {
            float lp = 0.0f;
            float bp = 0.0f;
            float hp = 0.0f;
        };

        // Clears the state too. Call before use and when the rate changes.
        void prepare (Real sampleRate) noexcept;

        void reset() noexcept;

        // Hz and Q. Both are clamped: the cutoff under Nyquist, Q above 0.
        void setCutoff (float cutoffHz, float q) noexcept;

        // k = 1/Q: hp + k·bp + lp == the input.
        Real dampingK() const noexcept { return k_; }
        Real a2() const noexcept { return a2_; }
        Real a3() const noexcept { return a3_; }

        // Inline, no libm: this is the hot path.
        Outputs processSample (float x) noexcept
        {
            const Real v0 = static_cast<Real> (x);
            const Real v3 = v0 - ic2eq_;
            const Real v1 = a1_ * ic1eq_ + a2_ * v3;
            const Real v2 = ic2eq_ + a2_ * ic1eq_ + a3_ * v3;
            ic1eq_ = 2.0 * v1 - ic1eq_;
            ic2eq_ = 2.0 * v2 - ic2eq_;

            const Real lp = v2;
            const Real bp = v1;
            const Real hp = v0 - k_ * v1 - v2;

            return { static_cast<float> (lp),
                static_cast<float> (bp),
                static_cast<float> (hp) };
        }

    private:
        Real sampleRate_ = 48000.0;
        Real g_ = 0.0; // tan(pi · fc / fs)
        Real k_ = 1.0; // 1 / q
        Real a1_ = 0.0, a2_ = 0.0, a3_ = 0.0;
        Real ic1eq_ = 0.0, ic2eq_ = 0.0; // the integrators
    };
}
