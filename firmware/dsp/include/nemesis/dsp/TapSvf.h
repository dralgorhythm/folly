#include <nemesis/dsp/Real.h>
#include <nemesis/dsp/Svf.h>
#pragma once

namespace nemesis::dsp
{
    // FIREFORK #1556: `TptSvf` for a place that wants ONE mix of its taps, out = in·x + bp·band + lp·low, with the mix worked out
    // beforehand: the same filter to the last rounding, in 7 operations a sample where step() and the mixing take 11.
    //
    // How: the two integrators z1, z2 are read in another basis, z1 = 2·a2·s1 and z2 = 2·a3·(2·s2 − s1), where they run as
    //     s1' = r·s1 + (x − e·s2),   s2' = s2 + s1',      e = 4·a3,  r = 1 − 2·k·a2
    // and any mix of the taps is c0·x + c1·s1 + c2·s2. s2 is an integrator, so a corner at 15 Hz is as exact in float as TptSvf's.
    // A moved corner hands z1 and z2 over, as TptSvf keeps them: a glide sounds the same.
    class TapSvf
    {
    public:
        void reset() noexcept { s1_ = 0.0; s2_ = 0.0; }

        void setCutoff (Real sampleRate, float hz, float q) noexcept
        {
            TptSvf f;
            f.prepare (sampleRate);
            f.setCutoff (hz, q);
            const Real a2 = f.a2(), a3 = f.a3();
            const Real z1 = a2_ * s1_, z2 = a3_ * (2.0 * s2_ - s1_); // (both halved)
            s1_ = z1 / a2;
            s2_ = 0.5 * (z2 / a3 + s1_);
            a2_ = a2;
            a3_ = a3;
            k_ = f.dampingK();
            e_ = 4.0 * a3;
            r_ = 1.0 - 2.0 * k_ * a2;
        }

        // What comes out. Call it again after setCutoff().
        void mix (Real in, Real bp, Real lp) noexcept
        {
            const Real ka2 = k_ * a2_;
            c0_ = in + bp * a2_ + lp * a3_;
            c1_ = 2.0 * (bp * a2_ * (1.0 - ka2) - lp * a3_ * ka2);
            c2_ = e_ * (lp * (1.0 - a3_) - bp * a2_);
        }
        void mixHigh (Real in, Real hp) noexcept { mix (in + hp, -hp * k_, -hp); }

        Real dampingK() const noexcept { return k_; }

        // In a loop's own registers, as TptSvf::Held
        struct Held
        {
            Real c0, c1, c2, e, r, s1, s2;
            Real step (Real x) noexcept
            {
                Real y = c0 * x;
                y += rest();
                advance (x);
                return y;
            }
            Real rest() const noexcept { return c1 * s1 + c2 * s2; }
            void advance (Real x) noexcept
            {
                x -= e * s2;
                s1 = r * s1 + x;
                s2 += s1;
            }
        };
        [[nodiscard]] Held hold() const noexcept { return { c0_, c1_, c2_, e_, r_, s1_, s2_ }; }
        void keep (const Held& h) noexcept { s1_ = h.s1; s2_ = h.s2; }

    private:
        Real a2_ = 0.0, a3_ = 0.0, k_ = 1.0;
        Real c0_ = 0.0, c1_ = 0.0, c2_ = 0.0, e_ = 0.0, r_ = 0.0, s1_ = 0.0, s2_ = 0.0;
    };
}
