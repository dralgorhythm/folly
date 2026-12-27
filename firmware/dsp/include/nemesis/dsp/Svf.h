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
            float notch = 0.0f;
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
            const Real notch = v0 - k_ * v1; // hp + lp

            return { static_cast<float> (lp),
                static_cast<float> (bp),
                static_cast<float> (hp),
                static_cast<float> (notch) };
        }

        // The filter in a loop's own registers: hold(), step() a sample at a time, keep(). lp and bp are the last step's.
        struct Held
        {
            Real a1, a2, a3, k, z1, z2;
            Real lp = 0.0, bp = 0.0;
            void step (const Real x) noexcept
            {
                const Real v3 = x - z2;
                bp = a1 * z1 + a2 * v3;
                lp = z2 + a2 * z1;
                lp += a3 * v3;
                z1 = 2.0 * bp - z1;
                z2 = 2.0 * lp - z2;
            }
            [[nodiscard]] Real hp (const Real x) const noexcept { return x - k * bp - lp; }
        };
        [[nodiscard]] Held hold() const noexcept { return { a1_, a2_, a3_, k_, ic1eq_, ic2eq_ }; }
        void keep (const Held& h) noexcept { ic1eq_ = h.z1; ic2eq_ = h.z2; }

    private:
        Real sampleRate_ = 48000.0;
        Real g_ = 0.0; // tan(pi · fc / fs)
        Real k_ = 1.0; // 1 / q
        Real a1_ = 0.0, a2_ = 0.0, a3_ = 0.0;
        Real ic1eq_ = 0.0, ic2eq_ = 0.0; // the integrators
    };
}
