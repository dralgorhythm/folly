#include <nemesis/dsp/Real.h>
#include <nemesis/dsp/FastMath.h>
#include <nemesis/dsp/GampEffect.h>

#include "core/Cold.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace nemesis::dsp
{
    namespace
    {
        [[nodiscard]] Real clampD (Real v, Real lo, Real hi) noexcept
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        // Under the lowest bass note, and fast enough that a moved bias doesn't thump.
        constexpr Real kDcBlockHz = 15.0;

        // Butterworth: a shelf adds no ripple to the band beside it.
        constexpr float kShelfQ = 0.70710678118654752f;

        constexpr Real kMaxGainDb = 60.0;

        // S(u) at |u| = 1 (see the header).
        constexpr float kXfmrCeiling = 8.0f / 9.0f;
        // Under this step of u the crossover's divided difference is not taken: it would divide by nearly 0.
        constexpr Real kXoverEps = 1.0e-5;

        // The models. Units are in the field names.
        //   sag      Attacks are tens of ms on purpose: one of 2 to 10 ms is over before it is heard (0.01 dB of movement), and that is only a
        //            quieter amp.
        //   makeup   Measured on a 110 Hz band-limited saw at a gain of 15.31 dB, tone at noon, 4×12 and Dynamic mic: the models then sit within a
        //            dB of each other and of dry. Cabinets keep their own loudness. Measure again when another column moves.
        //   xfmr     The bass amp's saturates most.
        constexpr GampEffect::Voicing kVoicing[GampEffect::kNumModels] = {
            // stages, gainOff, stgGain, bias, interHp, stageLp, makeup, pwrDrive, sag, atk, rel, xfmr, xover
            { 1, -14.0, 0.0, 0.03, 12.0, 12000.0, -3.15, 1.5, 0.12, 30.0, 60.0, 1.0, 0.20 }, // Clean
            { 2, -6.0, 6.0, 0.16, 60.0, 10000.0, -6.85, 6.8, 0.35, 25.0, 40.0, 1.3, 0.15 }, // Crunch
            { 3, -4.0, 8.0, 0.10, 120.0, 8000.0, -5.80, 6.0, 0.45, 40.0, 120.0, 1.3, 0.15 }, // Lead
            { 4, 0.0, 10.0, 0.20, 220.0, 7000.0, -2.45, 4.0, 0.05, 8.0, 20.0, 1.0, 0.25 }, // Hi-gain
            { 2, -10.0, 4.0, 0.08, 40.0, 6000.0, -3.30, 1.0, 0.15, 20.0, 80.0, 1.9, 0.20 }, // Bass
        };

        // midOffsetDb is each amp's own colour at noon: a scoop below 0, a hump above.
        constexpr GampEffect::Tone kTone[GampEffect::kNumModels] = {
            // bassHz, midHz, midQ, trebleHz, presenceHz, rangeDb, midOffsetDb
            { 90.0, 400.0, 0.70, 3000.0, 4500.0, 10.0, -3.0 }, // Clean: Fender, scooped
            { 110.0, 650.0, 0.80, 2600.0, 3800.0, 12.0, 0.0 }, // Crunch: Marshall/Vox
            { 120.0, 800.0, 0.90, 2800.0, 4000.0, 12.0, 2.0 }, // Lead: the hump
            { 100.0, 700.0, 0.90, 3200.0, 4200.0, 14.0, -4.0 }, // Hi-gain: modern scoop
            { 60.0, 500.0, 0.70, 2200.0, 3000.0, 12.0, -2.0 }, // Bass: contour
        };

        // The published circuits' parts: C1 C2 C3 (treble, bass, mid caps), R1 R2 R3 R4 (treble, bass, mid pots, slope resistor).
        constexpr GampEffect::ToneNetwork kNetwork[GampEffect::kNumModels] = {
            { 250.0e-12, 20.0e-9, 20.0e-9, 250.0e3, 1.0e6, 25.0e3, 56.0e3 }, // Clean: '59 Bassman 5F6-A
            { 470.0e-12, 22.0e-9, 22.0e-9, 220.0e3, 1.0e6, 22.0e3, 33.0e3 }, // Crunch: JCM800
            { 500.0e-12, 22.0e-9, 22.0e-9, 250.0e3, 1.0e6, 25.0e3, 33.0e3 }, // Lead: plexi Marshall
            { 250.0e-12, 100.0e-9, 47.0e-9, 250.0e3, 250.0e3, 25.0e3, 100.0e3 }, // Hi-gain: Mesa-style
            { 250.0e-12, 100.0e-9, 47.0e-9, 250.0e3, 250.0e3, 10.0e3, 100.0e3 }, // Bass: blackface Twin
        };
        // exp((p − 1)·k): noon stands at 18 % of the track, as on a real log pot.
        constexpr Real kBassTaper = 3.4;

        // Yeh & Smith's H(s) = (b1 s + b2 s² + b3 s³) / (1 + a1 s + a2 s² + a3 s³) at (l, m, t) = (bass, mid, treble).
        void networkPolys (const GampEffect::ToneNetwork& n, const Real l, const Real m, const Real t, Real (&b)[4], Real (&a)[4]) noexcept
        {
            const Real c1 = n.c1, c2 = n.c2, c3 = n.c3, r1 = n.r1, r2 = n.r2, r3 = n.r3, r4 = n.r4;
            b[0] = 0.0;
            b[1] = t * c1 * r1 + m * c3 * r3 + l * (c1 * r2 + c2 * r2) + (c1 * r3 + c2 * r3);
            b[2] = t * (c1 * c2 * r1 * r4 + c1 * c3 * r1 * r4) - m * m * (c1 * c3 * r3 * r3 + c2 * c3 * r3 * r3)
                   + m * (c1 * c3 * r1 * r3 + c1 * c3 * r3 * r3 + c2 * c3 * r3 * r3)
                   + l * (c1 * c2 * r1 * r2 + c1 * c2 * r2 * r4 + c1 * c3 * r2 * r4)
                   + l * m * (c1 * c3 * r2 * r3 + c2 * c3 * r2 * r3)
                   + (c1 * c2 * r1 * r3 + c1 * c2 * r3 * r4 + c1 * c3 * r3 * r4);
            const Real ccc = c1 * c2 * c3;
            b[3] = l * m * (ccc * r1 * r2 * r3 + ccc * r2 * r3 * r4) - m * m * (ccc * r1 * r3 * r3 + ccc * r3 * r3 * r4)
                   + m * (ccc * r1 * r3 * r3 + ccc * r3 * r3 * r4) + t * ccc * r1 * r3 * r4 - t * m * ccc * r1 * r3 * r4
                   + t * l * ccc * r1 * r2 * r4;
            a[0] = 1.0;
            a[1] = (c1 * r1 + c1 * r3 + c2 * r3 + c2 * r4 + c3 * r4) + m * c3 * r3 + l * (c1 * r2 + c2 * r2);
            a[2] = m * (c1 * c3 * r1 * r3 - c2 * c3 * r3 * r4 + c1 * c3 * r3 * r3 + c2 * c3 * r3 * r3)
                   + l * m * (c1 * c3 * r2 * r3 + c2 * c3 * r2 * r3) - m * m * (c1 * c3 * r3 * r3 + c2 * c3 * r3 * r3)
                   + l * (c1 * c2 * r2 * r4 + c1 * c2 * r1 * r2 + c1 * c3 * r2 * r4 + c2 * c3 * r2 * r4)
                   + (c1 * c2 * r1 * r4 + c1 * c3 * r1 * r4 + c1 * c2 * r3 * r4 + c1 * c2 * r1 * r3 + c1 * c3 * r3 * r4 + c2 * c3 * r3 * r4);
            a[3] = l * m * (ccc * r1 * r2 * r3 + ccc * r2 * r3 * r4) - m * m * (ccc * r1 * r3 * r3 + ccc * r3 * r3 * r4)
                   + m * (ccc * r3 * r3 * r4 + ccc * r1 * r3 * r3 - ccc * r1 * r3 * r4) + l * ccc * r1 * r2 * r4 + ccc * r1 * r3 * r4;
        }

        // A(s) = a3 (s + ρ)(s² + α s + β). An RC network's poles are real and negative, so the cubic has three real roots (the trigonometric
        // case); ρ is the fastest. The clamp catches a double root. The same pots give the same split, so a correction at noon is exactly 0.
        struct CubicSplit
        {
            Real rho, alpha, beta;
        };
        CubicSplit splitCubic (const Real (&a)[4]) noexcept
        {
            const Real p2 = a[2] / a[3], p1 = a[1] / a[3], p0 = a[0] / a[3];
            const Real q = (p2 * p2 - 3.0 * p1) / 9.0;
            const Real r = (2.0 * p2 * p2 * p2 - 9.0 * p2 * p1 + 27.0 * p0) / 54.0;
            const Real sq = std::sqrt (std::max (q, 0.0));
            const Real cosArg = sq > 0.0 ? std::clamp (r / (sq * sq * sq), -1.0, 1.0) : 1.0;
            const Real th = std::acos (cosArg);
            constexpr Real kTwoPi = 6.283185307179586;
            Real roots[3];
            for (int k = 0; k < 3; ++k)
                roots[k] = -2.0 * sq * std::cos ((th + kTwoPi * k) / 3.0) - p2 / 3.0;
            int f = 0;
            for (int k = 1; k < 3; ++k)
                if (roots[k] < roots[f])
                    f = k;
            const Real x = roots[(f + 1) % 3], y = roots[(f + 2) % 3];
            return { -roots[f], -(x + y), x * y };
        }

        // The cone's dip must stay well under the presence peak, 0.9 of an octave here: inside the peak's skirt it makes no dip at all
        // (1800 Hz against 2400 Hz came out as a 1.4× boost).
        constexpr GampEffect::Cab kCab[GampEffect::kNumCabs] = {
            // lfHz, lfDb, lfQ,  presHz, presDb, presQ,  lpHz,  notchHz, notchDb, notchQ
            { 95.0, 4.0, 1.10, 2400.0, 5.0, 0.90, 5000.0, 1300.0, -5.0, 1.60 }, // 4×12
            { 85.0, 2.5, 0.80, 2000.0, 3.5, 0.80, 5500.0, 1100.0, -4.0, 1.40 }, // 2×12 open
            { 110.0, 3.0, 1.00, 2600.0, 4.0, 1.00, 5200.0, 1400.0, -4.5, 1.50 }, // 1×12
            { 140.0, 2.0, 1.00, 3200.0, 5.0, 1.10, 6000.0, 1700.0, -4.0, 1.60 }, // 1×10
            { 60.0, 5.0, 0.90, 1500.0, 2.0, 0.70, 7000.0, 800.0, -3.0, 1.20 }, // 8×10 bass
            { 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 }, // Direct: never read
        };

        constexpr GampEffect::Mic kMic[GampEffect::kNumMics] = {
            // bellHz, bellDb, bellQ,  lpScale, lowShelfDb
            { 4500.0, 4.0, 1.20, 1.00, 1.5 }, // Dynamic
            { 8000.0, 2.5, 0.80, 1.35, 0.0 }, // Condenser
            { 1200.0, 1.5, 0.70, 0.75, 2.5 }, // Ribbon
        };
    }

    const GampEffect::Voicing& GampEffect::voicingFor (const Model m) noexcept
    {
        const int i = static_cast<int> (m);
        return kVoicing[i < 0 ? 0 : (i >= kNumModels ? kNumModels - 1 : i)];
    }

    const GampEffect::Tone& GampEffect::toneFor (const Model m) noexcept
    {
        const int i = static_cast<int> (m);
        return kTone[i < 0 ? 0 : (i >= kNumModels ? kNumModels - 1 : i)];
    }

    const GampEffect::ToneNetwork* GampEffect::toneNetworkFor (const Model m) noexcept
    {
        const int i = static_cast<int> (m);
        return i >= 0 && i < kNumModels ? &kNetwork[i] : nullptr;
    }

    Real GampEffect::bassPot (const Real percent) noexcept
    {
        return std::exp ((clampD (percent, 0.0, kTonePercentMax) / kTonePercentMax - 1.0) * kBassTaper);
    }

    Real GampEffect::linearPot (const Real percent) noexcept
    {
        return clampD (percent, 0.0, kTonePercentMax) / kTonePercentMax;
    }

    const GampEffect::Cab& GampEffect::cabFor (const Cabinet c) noexcept
    {
        const int i = static_cast<int> (c);
        return kCab[i < 0 ? 0 : (i >= kNumCabs ? kNumCabs - 1 : i)];
    }

    const GampEffect::Mic& GampEffect::micFor (const Microphone m) noexcept
    {
        const int i = static_cast<int> (m);
        return kMic[i < 0 ? 0 : (i >= kNumMics ? kNumMics - 1 : i)];
    }

    float GampEffect::preGainFor (const Model m, const Real gainDb) noexcept
    {
        const Real db = clampD (gainDb, 0.0, kGainDbMax) + voicingFor (m).gainOffsetDb;
        return static_cast<float> (std::pow (10.0, db / 20.0));
    }

    float GampEffect::stageGainFor (const Model m) noexcept
    {
        return static_cast<float> (std::pow (10.0, voicingFor (m).stageGainDb / 20.0));
    }

    float GampEffect::gainForDb (const Real db) noexcept
    {
        // Written so that −∞ and NaN both come out as silence.
        if (!(db > kSilenceDb))
            return 0.0f;
        return static_cast<float> (std::pow (10.0, clampD (db, kSilenceDb, kMaxGainDb) / 20.0));
    }

    float GampEffect::bandGainForPercent (const Real percent, const Real rangeDb, const Real offsetDb) noexcept
    {
        const Real p = clampD (percent, 0.0, kTonePercentMax);
        // At noon with no offset this is pow(10, 0): exactly 1.
        const Real db = (p / kToneNoonPercent - 1.0) * rangeDb + offsetDb;
        return static_cast<float> (std::pow (10.0, db / 20.0));
    }

    void GampEffect::prepare (const Real sampleRate)
    {
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
        // Makes refresh() reset every filter and land every glide.
        preparedRate_ = 0.0;
        fresh_ = true;

        refresh();
        prepared_ = true;
    }

    void GampEffect::reset() noexcept
    {
        // Runs in the audio interrupt.
        for (int s = 0; s < kMaxStages; ++s)
        {
            ch_.clip[s].reset();
            ch_.couple[s].reset();
            ch_.plate[s].reset();
        }
        ch_.dcBlock.reset();
        ch_.power.reset();
        for (TapSvf* f : filters())
            f->reset();
        ch_.netLp = 0.0;
        ch_.xoverU1 = 0.0;
        ch_.xoverT1 = 1.0; // at rest it stands in the middle of the band
        sagEnv_ = 0.0;
        lastOut_ = 0.0f;
        rail_ = 1.0f;
        for (Glide* g : glides())
            g->snap (g->target);
        for (Glide* g : { &gNetBass_, &gNetMid_, &gNetTreble_ })
            g->snap (g->target);
        resolveNetwork (gNetBass_.cur, gNetMid_.cur, gNetTreble_.cur);
        if (cornerLeft_ > 0)
        {
            cornerLeft_ = 0;
            cornerFrom_ = cornerTo_;
            applyCorners (cornerTo_);
        }
        gliding_ = false;
        fresh_ = true;
        mixTone();
        mixCab();
        primeClips();
    }

    void GampEffect::primeClips() noexcept
    {
        // An ADAA clip answers with the mean of its curve since the last sample. From a memory of 0 the first idle input, the bias, would read
        // half of shape(bias), and stage() taking all of it off leaves a spike of 0.1. One sample at the bias, thrown away, sets the memory.
        for (AdaaSoftClip& clip : ch_.clip)
            (void) clip.processSample (static_cast<float> (bias_));
    }

    // Each stage takes the whole run, so its state stays in registers: sample by sample through them all, a quarter of the instructions
    // were calls and state fetched and put back.

    void GampEffect::stage (const int s, float* x, const int n, const Slope gain) noexcept
    {
        // Bias, clip, and the bias's own share off again, between the coupling HP and the plate LP.
        AdaaSoftClip clip = ch_.clip[s];
        const Real coupleA = ch_.couple[s].a_, plateA = ch_.plate[s].a_;
        Real couple = ch_.couple[s].z_, plate = ch_.plate[s].z_;
        const float bias = static_cast<float> (bias_), offset = biasOffset_;
        float g = gain.from;
        for (int i = 0; i < n; ++i)
        {
            g += gain.by;
            const float in = x[i] * g;
            couple += coupleA * (static_cast<Real> (in) - couple);
            const float y = clip.processSample (in - static_cast<float> (couple) + bias) - offset;
            plate += plateA * (static_cast<Real> (y) - plate);
            x[i] = static_cast<float> (plate);
        }
        ch_.clip[s] = clip;
        ch_.couple[s].z_ = couple;
        ch_.plate[s].z_ = plate;
    }

    void GampEffect::split (float* x, float* low, const int n) noexcept
    {
        // LR4: two Butterworth sections a half. The first of both halves is one filter.
        TapSvf::Held a = ch_.xover1.hold(), l = ch_.xoverLo2.hold(), h = ch_.xoverHi2.hold();
        const Real topIn = xoverTopIn_, topBp = xoverTopBp_, topLp = xoverTopLp_;
        for (int i = 0; i < n; ++i)
        {
            const Real in = x[i], top = topIn * in + topBp * a.s1 + topLp * a.s2;
            low[i] = static_cast<float> (l.step (a.step (in)));
            x[i] = static_cast<float> (h.step (top));
        }
        ch_.xover1.keep (a);
        ch_.xoverLo2.keep (l);
        ch_.xoverHi2.keep (h);
    }

    void GampEffect::tone (float* x, const int n) noexcept
    {
        // The bell, then the network, three sections in series.
        TapSvf::Held m = ch_.midSvf.hold(), z = ch_.netZero.hold(), p = ch_.netPole.hold();
        const Real g = netG_, keep = 1.0 - 2.0 * g, in = 2.0 * g;
        const Real c0 = netGain_ * (1.0 + netE_ * g), c1 = netGain_ * netE_ * (1.0 - g); // the TPT one-pole at the fastest pole, and the gain
        Real s = ch_.netLp;
        for (int i = 0; i < n; ++i)
        {
            const Real v = p.step (z.step (m.step (x[i])));
            x[i] = static_cast<float> (c0 * v + c1 * s);
            s = keep * s + in * v;
        }
        ch_.midSvf.keep (m);
        ch_.netZero.keep (z);
        ch_.netPole.keep (p);
        ch_.netLp = s;
    }

    void GampEffect::powerAmp (float* x, const int n) noexcept
    {
        // The rail follows the previous output, so this stage can't be split into loops of its own.
        AdaaSoftClip clip = ch_.power;
        TapSvf::Held flux = ch_.xfmrFlux.hold();
        const Real atk = sagAttack_, rel = sagRelease_;
        const float drive = powerDrive_, sag = sagAmount_, inv = xfmrInvDrive_, ninth = inv / 9.0f;
        const Real depth = static_cast<Real> (xoverDepth_) * kXoverWidth * 0.125f;
        constexpr Real perW = 1.0f / kXoverWidth;
        Real env = sagEnv_, u1 = ch_.xoverU1, t1 = ch_.xoverT1;
        float out = lastOut_, rail = rail_;
        for (int i = 0; i < n; ++i)
        {
            const Real level = std::fabs (out);
            const Real a = level > env ? atk : rel;
            env = level + a * (env - level);
            const float droop = 1.0f - sag * static_cast<float> (env);
            rail = std::fmax (droop, kMinRail);
            float v = x[i] * drive / rail;
            // The crossover's distance from the straight line, D(u) = depth·w·u·(1 − u²)³ in the band, through first-order ADAA. Between two samples
            // in the band the divided difference is a polynomial. From one side to the other it is 0: D is odd.
            const Real u0 = static_cast<Real> (v) * perW;
            const bool within = std::fabs (u0) < 1.0f;
            if (within || t1 != 0.0f)
            {
                const Real t0 = within ? 1.0f - u0 * u0 : 0.0f;
                if (within && t1 != 0.0f)
                    v -= depth * (u0 + u1) * (t0 + t1) * (t0 * t0 + t1 * t1);
                else if (std::fabs (u0 - u1) > kXoverEps)
                    v -= depth * (t1 - t0) * (t1 + t0) * (t1 * t1 + t0 * t0) / (u0 - u1);
                t1 = t0;
            }
            u1 = u0;
            const float z = rail * clip.processSample (v);
            // The part of the flux the core can't carry: u⁹/(9g) under the knee, all past 8/(9g) above it.
            const float u = static_cast<float> (flux.step (z)); // gφ
            if (std::fabs (u) < 1.0f)
            {
                const float u2 = u * u;
                const float u4 = u2 * u2;
                out = z - u4 * u4 * u * ninth;
            }
            else
                out = z - (u - (u > 0.0f ? kXfmrCeiling : -kXfmrCeiling)) * inv;
            x[i] = out;
        }
        ch_.power = clip;
        ch_.xfmrFlux.keep (flux);
        ch_.xoverU1 = u1;
        ch_.xoverT1 = t1;
        sagEnv_ = env < 1.0e-30f ? 0.0f : env;
        lastOut_ = out;
        rail_ = rail;
    }

    DBOY_COLD void GampEffect::resolveNetwork (const float l, const float m, const float t) noexcept
    {
        const ToneNetwork* n = toneNetworkFor (model_);
        Real b[4], a[4];
        networkPolys (*n, static_cast<Real> (l), static_cast<Real> (m), static_cast<Real> (t), b, a);
        // N'(s) / N'_noon(s), N' = b1 + b2 s + b3 s², over the filter at the noon zeros (ω1² = b1n/b3n), as c0·x + c1·bp + c2·lp with
        // hp = x − k·bp − lp folded in. Each difference is formed so that at noon it is exactly 0.
        const Real w1 = std::sqrt (netB1n_ / netB3n_);
        netC0_ = static_cast<float> (b[3] / netB3n_);
        netC1_ = static_cast<float> ((b[2] * netB3n_ - b[3] * netB2n_) / (netB3n_ * netB3n_ * w1));
        netC2_ = static_cast<float> ((b[1] * netB3n_ - b[3] * netB1n_) / (netB1n_ * netB3n_));
        // A_noon(s) / A(s), split at the fastest pole.
        const CubicSplit k = splitCubic (a);
        const Real w = std::sqrt (k.beta);
        netD1_ = static_cast<float> ((netAlphaN_ - k.alpha) / w);
        netD2_ = static_cast<float> ((netBetaN_ - k.beta) / k.beta);
        netE_ = static_cast<float> ((netRhoN_ - k.rho) / k.rho);
        netGain_ = static_cast<float> (netA3n_ / a[3]);
        constexpr Real kTwoPi = 6.283185307179586;
        const Real g = fm::tan (std::min (k.rho / (2.0 * sampleRate_), 0.49 * 3.141592653589793));
        netG_ = g / (1.0 + g);
        ch_.netPole.setCutoff (sampleRate_, static_cast<float> (w / kTwoPi), static_cast<float> (w / k.alpha));
        ch_.netZero.mix (netC0_, netC1_, netC2_);
        ch_.netPole.mix (1.0, netD1_, netD2_);
    }

    void GampEffect::cabinet (float* x, const int n, const Slope mix) noexcept
    {
        // `mix` is the cabinet's share: under 1 it is crossfading to or from `Direct`.
        float dry[kMaxRun];
        const bool part = mix.from != 1.0f || mix.by != 0.0f;
        if (part)
            std::copy_n (x, n, dry);
        {
            // Side by side on one input, so each gain is exact at its own centre.
            TapSvf::Held lf = ch_.cabLf.hold(), pr = ch_.cabPres.hold(), nt = ch_.cabNotch.hold();
            const Real c0 = lf.c0 + pr.c0 + nt.c0;
            for (int i = 0; i < n; ++i)
            {
                const Real in = x[i];
                Real y = c0 * in;
                y += lf.rest();
                y += pr.rest();
                y += nt.rest();
                lf.advance (in);
                pr.advance (in);
                nt.advance (in);
                x[i] = static_cast<float> (y);
            }
            ch_.cabLf.keep (lf);
            ch_.cabPres.keep (pr);
            ch_.cabNotch.keep (nt);
        }
        // Then the mic, and last the top limit, after every peak that could add fizz.
        {
            TapSvf::Held b = ch_.micBell.hold(), w = ch_.micShelf.hold(), t = ch_.cabLp1.hold();
            const TapSvf::Held t2 = ch_.cabLp2.hold();
            Real u1 = t2.s1, u2 = t2.s2; // the first's twin: one set of coefficients
            for (int i = 0; i < n; ++i)
            {
                const Real v = t.step (w.step (b.step (x[i])));
                x[i] = static_cast<float> (t.c0 * v + t.c1 * u1 + t.c2 * u2);
                u1 = t.r * u1 + (v - t.e * u2);
                u2 += u1;
            }
            ch_.micBell.keep (b);
            ch_.micShelf.keep (w);
            ch_.cabLp1.keep (t);
            ch_.cabLp2.keep ({ t.c0, t.c1, t.c2, t.e, t.r, u1, u2 });
        }
        float m = mix.from;
        if (part)
            for (int i = 0; i < n; ++i)
            {
                m += mix.by;
                x[i] = dry[i] + m * (x[i] - dry[i]);
            }
    }

    void GampEffect::process (float* x, const int numSamples) noexcept
    {
        if (x == nullptr || !prepared_)
            return;
        for (int at = 0; at < numSamples;)
        {
            // In a glide the run is short: levels are drawn as lines and the filters stand still for it.
            const int n = std::min (numSamples - at, gliding_ ? kResolveEvery : kMaxRun);
            const float in0 = gPre_.cur, out0 = gOut_.cur, mix0 = gCabMix_.cur;
            if (gliding_)
                advanceGlides (n);
            const float per = 1.0f / static_cast<float> (n);
            const auto line = [per] (const float from, const Glide& g) { return Slope { from, (g.cur - from) * per }; };
            run (x + at, n, line (in0, gPre_), line (out0, gOut_), line (mix0, gCabMix_));
            at += n;
        }
        fresh_ = false; // a note may be sounding from here on: knobs glide
    }

    void GampEffect::run (float* x, const int n, const Slope pre, const Slope out, const Slope mix) noexcept
    {
        const int stages = voicingFor (model_).stages;
        const Slope inter { stageGain_, 0.0f };
        if (model_ == Model::Bass)
        {
            // Only the high band is driven, gain knob and all: driven low notes would reach the power amp's knee.
            float low[kMaxRun];
            split (x, low, n);
            for (int s = 0; s < stages; ++s)
                stage (s, x, n, s == 0 ? pre : inter);
            for (int i = 0; i < n; ++i)
                x[i] += low[i];
            tone (x, n);
        }
        else
            for (int s = 0; s < stages; ++s)
            {
                stage (s, x, n, s == 0 ? pre : inter);
                if (s == 0)
                    tone (x, n); // here, as in a real amp: it shapes what the later stages distort
            }
        powerAmp (x, n);
        {
            // The DC blocker, presence and the level.
            TapSvf::Held p = ch_.presenceSvf.hold();
            const Real dcA = ch_.dcBlock.a_;
            Real dc = ch_.dcBlock.z_;
            float level = out.from;
            for (int i = 0; i < n; ++i)
            {
                level += out.by;
                dc += dcA * (static_cast<Real> (x[i]) - dc);
                const Real y = x[i] - dc;
                x[i] = static_cast<float> (p.step (y)) * level;
            }
            ch_.dcBlock.z_ = dc;
            ch_.presenceSvf.keep (p);
        }
        if (mix.from != 0.0f || mix.by != 0.0f)
            cabinet (x, n, mix);
    }

    DBOY_COLD void GampEffect::advanceGlides (const int n) noexcept
    {
        // Each moves its own filters' coefficients; a gain that glides moves none.
        const auto move = [n] (const std::initializer_list<Glide*> some) {
            bool moved = false;
            for (Glide* g : some)
                moved = g->advance (n) || moved;
            return moved;
        };
        bool any = move ({ &gPre_, &gOut_, &gCabMix_ });
        const bool tone = move ({ &gMid_, &gPresence_ });
        bool cab = move ({ &gCabLf_, &gCabPres_, &gCabNotch_, &gMicBell_, &gMicShelf_ });
        if (cornerLeft_ > 0)
        {
            cornerLeft_ = std::max (cornerLeft_ - n, 0);
            applyCorners (cornersInForce());
            cab = true;
        }
        const bool pots = move ({ &gNetBass_, &gNetMid_, &gNetTreble_ });
        if (tone)
            mixTone();
        if (cab)
            mixCab();
        if (pots)
            resolveNetwork (gNetBass_.cur, gNetMid_.cur, gNetTreble_.cur); // the targets themselves on the last step
        gliding_ = any || tone || cab || pots;
    }

    GampEffect::Corners GampEffect::cornersInForce() const noexcept
    {
        if (cornerLeft_ == 0)
            return cornerTo_;
        const Real t = 1.0 - static_cast<Real> (cornerLeft_) / static_cast<Real> (cornerLen_);
        Corners k = cornerTo_;
        for (std::size_t i = 0; i < k.size(); ++i)
        {
            const Corner& a = cornerFrom_[i];
            k[i].hz = static_cast<float> (static_cast<Real> (a.hz) * std::exp (t * cornerLnRatio_[i]));
            k[i].q = static_cast<float> (static_cast<Real> (a.q) + t * static_cast<Real> (cornerTo_[i].q - a.q));
        }
        return k;
    }

    DBOY_COLD void GampEffect::applyCorners (const Corners& k) noexcept
    {
        ch_.cabLf.setCutoff (sampleRate_, k[0].hz, k[0].q);
        ch_.cabPres.setCutoff (sampleRate_, k[1].hz, k[1].q);
        ch_.cabNotch.setCutoff (sampleRate_, k[2].hz, k[2].q);
        ch_.cabLp1.setCutoff (sampleRate_, k[3].hz, k[3].q);
        ch_.cabLp2.setCutoff (sampleRate_, k[3].hz, k[3].q);
        ch_.micBell.setCutoff (sampleRate_, k[4].hz, k[4].q);
    }

    DBOY_COLD void GampEffect::applyModel() noexcept
    {
        const Voicing& v = voicingFor (model_);
        if (sampleRate_ != preparedRate_)
            for (TapSvf* f : filters())
                f->reset();
        preparedRate_ = sampleRate_;
        cornerModel_ = model_;
        const Tone& tn = toneFor (model_);
        const ToneNetwork* net = toneNetworkFor (model_);
        for (int s = 0; s < kMaxStages; ++s)
        {
            ch_.couple[s].setCutoff (v.interHpHz, sampleRate_);
            ch_.plate[s].setCutoff (v.stageLpHz, sampleRate_);
        }
        ch_.dcBlock.setCutoff (kDcBlockHz, sampleRate_);
        ch_.midSvf.setCutoff (sampleRate_, static_cast<float> (tn.midHz), static_cast<float> (tn.midQ));
        ch_.presenceSvf.setCutoff (sampleRate_, static_cast<float> (tn.presenceHz), kShelfQ);
        midK_ = static_cast<float> (ch_.midSvf.dampingK());
        // The noon pots go through float, as the glides hold them: then a pot that lands on noon gives these very numbers.
        {
            const auto bass = static_cast<Real> (static_cast<float> (bassPot (kToneNoonPercent)));
            const auto mid = static_cast<Real> (static_cast<float> (linearPot (kToneNoonPercent)));
            Real b[4], a[4];
            networkPolys (*net, bass, mid, mid, b, a);
            netB1n_ = b[1];
            netB2n_ = b[2];
            netB3n_ = b[3];
            netA3n_ = a[3];
            const CubicSplit k = splitCubic (a);
            netRhoN_ = k.rho;
            netAlphaN_ = k.alpha;
            netBetaN_ = k.beta;
            const Real w1 = std::sqrt (b[1] / b[3]);
            ch_.netZero.setCutoff (sampleRate_, static_cast<float> (w1 / 6.283185307179586), static_cast<float> (w1 / (b[2] / b[3])));
        }
        ch_.micShelf.setCutoff (sampleRate_, static_cast<float> (kMicShelfHz), kShelfQ);
        // The LR4 crossover: Butterworth sections, two a half.
        ch_.xover1.setCutoff (sampleRate_, static_cast<float> (kBassXoverHz), kShelfQ);
        ch_.xoverLo2.setCutoff (sampleRate_, static_cast<float> (kBassXoverHz), kShelfQ);
        ch_.xoverHi2.setCutoff (sampleRate_, static_cast<float> (kBassXoverHz), kShelfQ);
        // The first filter puts out both halves.
        ch_.xover1.mixHigh (0.0, 1.0);
        const TapSvf::Held top = ch_.xover1.hold();
        xoverTopIn_ = top.c0;
        xoverTopBp_ = top.c1;
        xoverTopLp_ = top.c2;
        ch_.xover1.mix (0.0, 0.0, 1.0);
        ch_.xoverLo2.mix (0.0, 0.0, 1.0);
        ch_.xoverHi2.mixHigh (0.0, 1.0);
        powerDrive_ = gainForDb (v.powerDriveDb);
        sagAmount_ = static_cast<float> (clampD (v.sagAmount, 0.0, 0.9));
        // A one-pole's memory over `ms`.
        const auto alpha = [&] (Real ms) { return std::exp (-1.0 / (ms * 1.0e-3 * sampleRate_)); };
        sagAttack_ = alpha (v.sagAttackMs);
        sagRelease_ = alpha (v.sagReleaseMs);
        // Q = ½ is two real poles in one place.
        xfmrDrive_ = static_cast<float> (v.xfmrDrive);
        xfmrInvDrive_ = 1.0f / xfmrDrive_;
        xoverDepth_ = static_cast<float> (v.xoverDepth);
        ch_.xfmrFlux.setCutoff (sampleRate_, static_cast<float> (kXfmrFluxHz), 0.5f);
        // k·bp is 1 at the corner and 2w/(1+w²) at w = f/fc: divided out, φ at kXfmrRefHz reads as amplitude.
        const Real w = kXfmrRefHz / kXfmrFluxHz;
        xfmrK_ = static_cast<float> (ch_.xfmrFlux.dampingK() * (1.0 + w * w) / (2.0 * w));
        ch_.xfmrFlux.mix (0.0, xfmrDrive_ * xfmrK_, 0.0); // gφ
    }

    DBOY_COLD void GampEffect::refresh() noexcept
    {
        const Voicing& v = voicingFor (model_);

        preGain_ = preGainFor (model_, gainDb_);
        stageGain_ = stageGainFor (model_);
        const Real previousBias = bias_;
        bias_ = v.bias;
        // Exact for the ADAA clip too: a constant input gives shape(bias).
        biasOffset_ = static_cast<float> (AdaaSoftClip::shape (bias_));
        // A moved bias takes the clips' memory along, or the step spikes. Only then: priming writes audio state, which a knob must not touch.
        if (bias_ != previousBias)
            primeClips();

        if (sampleRate_ != preparedRate_ || model_ != cornerModel_)
            applyModel();
        const Tone& tn = toneFor (model_);
        // The bell keeps the model's own midOffsetDb; the three knobs go to the network.
        midGain_ = bandGainForPercent (kToneNoonPercent, tn.rangeDb, tn.midOffsetDb);
        presenceGain_ = bandGainForPercent (presencePercent_, tn.rangeDb);

        // `Direct` keeps the last real cabinet's coefficients, so a switch to it fades that one out.
        if (cab_ != Cabinet::Direct)
            voicedCab_ = cab_;
        const Cab& cb = cabFor (voicedCab_);
        const Mic& mc = micFor (mic_);
        // A cabinet that comes in after `Direct` had settled starts from rest: its filters haven't run and hold an old note.
        const bool stageOut = gCabMix_.cur == 0.0f && gCabMix_.left == 0;
        const bool reEnter = cab_ != Cabinet::Direct && stageOut;
        cabLfGain_ = gainForDb (cb.lfDb);
        cabPresGain_ = gainForDb (cb.presDb);
        cabNotchGain_ = gainForDb (cb.notchDb);
        micBellGain_ = gainForDb (mc.bellDb);
        micShelfGain_ = gainForDb (mc.lowShelfDb);
        const Real lpHz = cb.lpHz * mc.lpScale;
        if (reEnter)
            for (TapSvf* f : { &ch_.cabLf, &ch_.cabPres, &ch_.cabNotch, &ch_.cabLp1, &ch_.cabLp2, &ch_.micBell, &ch_.micShelf })
                f->reset();
        // With nothing sounding through them the corners land at once; otherwise they glide from the corners in force. The same corners sent
        // again let a glide run on.
        const Corners corners { { { static_cast<float> (cb.lfHz), static_cast<float> (cb.lfQ) },
            { static_cast<float> (cb.presHz), static_cast<float> (cb.presQ) },
            { static_cast<float> (cb.notchHz), static_cast<float> (cb.notchQ) },
            { static_cast<float> (lpHz), kShelfQ },
            { static_cast<float> (mc.bellHz), static_cast<float> (mc.bellQ) } } };
        if (fresh_ || model_ != glideModel_ || stageOut)
        {
            cornerFrom_ = corners;
            cornerTo_ = corners;
            cornerLeft_ = 0;
            applyCorners (corners);
        }
        else if (corners != cornerTo_)
        {
            cornerFrom_ = cornersInForce();
            cornerTo_ = corners;
            for (int i = 0; i < kCorners; ++i)
            {
                const auto ui = static_cast<std::size_t> (i);
                cornerLnRatio_[ui] = std::log (static_cast<Real> (cornerTo_[ui].hz) / static_cast<Real> (cornerFrom_[ui].hz));
            }
            cornerLen_ = std::max (1, static_cast<int> (std::lround (kGlideMs * 0.001 * sampleRate_)));
            cornerLeft_ = cornerLen_;
        }
        // The bells' k at the target corners.
        const auto kAt = [] (const Corner& k) { return static_cast<float> (1.0 / static_cast<Real> (k.q)); };
        cabLfK_ = kAt (corners[0]);
        cabPresK_ = kAt (corners[1]);
        cabNotchK_ = kAt (corners[2]);
        micBellK_ = kAt (corners[4]);

        // Added before the conversion, so a level of −∞ is still exactly 0.
        outGain_ = gainForDb (levelDb_ + v.makeupDb);

        // Each gain glides as the loop uses it, k·(A − 1) and not A.
        const int glideLen = std::max (1, static_cast<int> (std::lround (kGlideMs * 0.001 * sampleRate_)));
        // A new model lands at once: a glide would walk one model's gain through another's stages.
        const bool snap = fresh_ || model_ != glideModel_;
        glideModel_ = model_;
        const auto glideTo = [snap, glideLen] (Glide& g, const float target) {
            if (snap)
                g.snap (target);
            else
                g.moveTo (target, glideLen);
        };
        glideTo (gPre_, preGain_);
        glideTo (gMid_, midK_ * (midGain_ - 1.0f));
        glideTo (gPresence_, presenceGain_ - 1.0f);
        glideTo (gCabLf_, cabLfK_ * (cabLfGain_ - 1.0f));
        glideTo (gCabPres_, cabPresK_ * (cabPresGain_ - 1.0f));
        glideTo (gCabNotch_, cabNotchK_ * (cabNotchGain_ - 1.0f));
        glideTo (gMicBell_, micBellK_ * (micBellGain_ - 1.0f));
        glideTo (gMicShelf_, micShelfGain_ - 1.0f);
        glideTo (gOut_, outGain_);
        glideTo (gCabMix_, cab_ == Cabinet::Direct ? 0.0f : 1.0f);
        glideTo (gNetBass_, static_cast<float> (bassPot (bassPercent_)));
        glideTo (gNetMid_, static_cast<float> (linearPot (midPercent_)));
        glideTo (gNetTreble_, static_cast<float> (linearPot (treblePercent_)));
        gliding_ = cornerLeft_ > 0 || gNetBass_.left > 0 || gNetMid_.left > 0 || gNetTreble_.left > 0;
        for (const Glide* g : glides())
            gliding_ = gliding_ || g->left > 0;
        // What glides sets its own filters as it goes (advanceGlides).
        if (snap)
        {
            resolveNetwork (gNetBass_.cur, gNetMid_.cur, gNetTreble_.cur);
            mixTone();
        }
        if (snap || stageOut)
            mixCab();
    }

    DBOY_COLD void GampEffect::mixTone() noexcept
    {
        ch_.midSvf.mix (1.0, gMid_.cur, 0.0);
        ch_.presenceSvf.mixHigh (1.0, gPresence_.cur);
    }

    DBOY_COLD void GampEffect::mixCab() noexcept
    {
        // Side by side: one of the three carries the sound itself.
        ch_.cabLf.mix (1.0, gCabLf_.cur, 0.0);
        ch_.cabPres.mix (0.0, gCabPres_.cur, 0.0);
        ch_.cabNotch.mix (0.0, gCabNotch_.cur, 0.0);
        ch_.micBell.mix (1.0, gMicBell_.cur, 0.0);
        ch_.micShelf.mix (1.0, 0.0, gMicShelf_.cur);
        ch_.cabLp1.mix (0.0, 0.0, 1.0);
    }
}
