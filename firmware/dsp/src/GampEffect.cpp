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

        // §0.7's DC blocker, at BASE rate after the whole nonlinear core. 15 Hz is below the
        // lowest note a bass amp is asked for and above the rate at which a bias step would be
        // audible as a thump.
        constexpr Real kDcBlockHz = 15.0;

        // [leaf 2] The Q of the three SHELF sections (the bell has its own, per model): Butterworth,
        // i.e. the flattest second-order response, so a shelf's own skirt adds no ripple of its
        // own to the band next door.
        constexpr float kShelfQ = 0.70710678118654752f;

        // The upper rail on `gainForDb`. The `level` row stops at +12 dB and the makeup is a
        // trim, so this is a caller-bug guard rather than a musical limit.
        constexpr Real kMaxGainDb = 60.0;

        // [D-M-0304] S(u) = u − u⁹/9 saturates at ±8/9 — see the header's transformer note.
        constexpr float kXfmrCeiling = 8.0f / 9.0f;
        // …and the crossover's ADAA ill-conditioning guard (AdaaSoftClip's own figure).
        constexpr Real kXoverEps = 1.0e-5;

        // ===================== §8's VOICING SELECTION SUMMARY, AS DATA =====================
        // One row per `Model`, in `kAmpModels` storage order. See the header's `Voicing` note:
        // amp_modelling.md gives each field's SHAPE and a range, so the figures are picks and
        // the tests pin the properties they exist for.
        //
        //  stages  §8's "gain stages" column verbatim: Clean 1–2 mostly linear · Crunch 2 ·
        //          Lead 3–4 · Hi-gain 4–6 · Bass "clean + driven high band" · Acoustic none.
        //          Hi-gain takes the bottom of its range because four cascaded ADAA clips
        //          already reach §4's "enormous gain" and the fifth costs 8× its own arithmetic.
        //  os      §0.2's table: 2–4× clean/acoustic · 4× crunch · 4–8× lead · 8–16× hi-gain.
        //          `AdaaSoftClip` carries part of the floor by construction (M1-02's whole
        //          point), so each voicing takes the LOW end of its bracket and the
        //          `[gamp][alias]` case is what says that was enough.
        //  gainOff the model's gain STRUCTURE — what the row's dB means here. At the shipped
        //          row (15.31 dB) this puts Clean 1.3 dB into one stage (§1.2's "gain stages
        //          run well below clipping") and Hi-gain 15.3 dB into four.
        //  stgGain §0.3's inter-stage gain ("progressively more saturated", §3.2), applied at
        //          stages 2..N so the cascade compounds rather than repeating one curve.
        //  bias    §0.3's grid-bias offset → asymmetry → EVEN harmonics. Crunch is the voicing
        //          §2.2 makes the strongest claim for ("asymmetric clipping → strong even
        //          harmonics → the warm, vocal grind"); Clean is nearly symmetric because §1
        //          wants clarity; Acoustic has none because §6 has no clipper at all.
        //  interHp §0.3/§4.2's TIGHTNESS, and the field with the widest spread on purpose:
        //          12 Hz on Clean is a plain coupling cap, while Hi-gain's 220 Hz is §4.2's
        //          "remove the lows BEFORE they are distorted" — the single most important
        //          high-gain lever the spec names. Crunch stays modest per §2.2 ("this voicing
        //          wants some low-end push, not surgical tightness").
        //  pwrDrive §0.5's class-AB pair, in dB — §2.3 makes Crunch's power-amp drive "the source
        //          of the crunch" (the hottest of the six), §5 gives the bass amp "lots of
        //          headroom" (unity) and Acoustic none at all (the stage is skipped).
        //  sag/atk/rel §0.5's B+ droop and its RC, inside §0.5's own 10–100 ms — BOTH directions,
        //          which is what makes the droop audible as a gesture: a supply that collapsed
        //          instantly would just be a quieter amp, while one that takes tens of
        //          milliseconds is the "compresses then blooms back" §0.5 describes (a first
        //          measurement used 2–10 ms attacks and the droop had finished before the first
        //          window opened — 0.01 dB, indistinguishable from a static clipper). The column where
        //          §8's voicings disagree most: §2.2 "prominent and fast-ish" (Crunch, the touch
        //          response), §3.2 "heavy, slow sag" (Lead, the sustain), §4.2 "tight (fast/no
        //          sag)" (Hi-gain, definition over bloom), §1.2 "mild" (Clean, the bloom).
        //  stageLp §0.3's plate-load/Miller roll-off (">10–20 kHz" at the clean end), coming
        //          down as the gain climbs because a dark cascade is what keeps a high-gain
        //          model from fizzing before the cab even sees it.
        //  makeup  the measured per-model output trim — see the header. Fitted on a 110 Hz
        //          band-limited saw at the shipped `gain` row, the tone stack at NOON and the
        //          shipped cabinet (4×12 through a dynamic mic), so the six sit within a dB of
        //          each other and of dry (`[gamp][level]` is the assertion). [leaf 3] re-fitted
        //          them once, by the ~3–4 dB §0.6's LF-resonance and presence peaks add: the CAB
        //          row keeps its own level character on purpose (an 8×10 really is louder than a
        //          DI), so what is normalised is the MODEL axis, at the shipped cabinet.
        //  xfmr    [D-M-0304] §0.5's output transformer, 1/(core flux at the knee). §5.2 makes the
        //          SVT's LF saturation "more audible here and musically useful" — Bass carries
        //          the most; the guitar voicings a touch, Hi-gain least (§4.2 wants definition).
        //  xover   [D-M-0304] §0.5's class-AB crossover, the slope dip at zero. Hi-gain's pair is
        //          biased coldest; Clean's is where it is HEARD (§1's quiet picked notes).
        constexpr GampEffect::Voicing kVoicing[GampEffect::kNumModels] = {
            // stages, os, gainOff, stgGain, bias, interHp, stageLp, makeup, pwrDrive, sag, atk, rel, xfmr, xover
            { 1, 2, -14.0, 0.0, 0.03, 12.0, 12000.0, -3.15, 1.5, 0.12, 30.0, 60.0, 1.0, 0.20 }, // Clean
            { 2, 4, -6.0, 6.0, 0.16, 60.0, 10000.0, -6.85, 6.8, 0.35, 25.0, 40.0, 1.3, 0.15 }, // Crunch
            { 3, 4, -4.0, 8.0, 0.10, 120.0, 8000.0, -5.80, 6.0, 0.45, 40.0, 120.0, 1.3, 0.15 }, // Lead
            { 4, 8, 0.0, 10.0, 0.20, 220.0, 7000.0, -2.45, 4.0, 0.05, 8.0, 20.0, 1.0, 0.25 }, // Hi-gain
            { 2, 4, -10.0, 4.0, 0.08, 40.0, 6000.0, -3.30, 1.0, 0.15, 20.0, 80.0, 1.9, 0.20 }, // Bass
        };

        // ==================== §0.4's TONE STACK + §0.5's PRESENCE, AS DATA ====================
        // Same storage order, same owner-tunable-default status. §0.4 names the TOPOLOGIES and
        // their character rather than figures, so what is spec-derived here is the ORDERING and
        // the SIGNS, and those are what the tests pin:
        //   * `midHz` climbs 400 → 800 Hz across the guitar voicings, because §0.4's Fender
        //     stack scoops around 400 Hz while a Marshall's midrange presence sits higher and
        //     §3.2's lead hump is "~500 Hz–1 kHz".
        //   * `midOffsetDb` is the BASELINE tilt at noon and it is the sharpest per-model
        //     statement in the table: §1's Fender is "pronounced mid scoop" (−3), §2's
        //     Marshall/Vox is mid-FORWARD (0), §3.2's lead wants the hump (+2), §4.3 offers a
        //     modern scoop (−4) and §5's bass amp a mild contour (−2). Acoustic is flat (§6.3).
        //   * `presenceHz` is the NFB shelf's corner, ~3–4.5 kHz on an amp; on Acoustic the same
        //     filter is §6.3's "air / sparkle" and sits at 8 kHz.
        constexpr GampEffect::Tone kTone[GampEffect::kNumModels] = {
            // bassHz, midHz, midQ, trebleHz, presenceHz, rangeDb, midOffsetDb
            { 90.0, 400.0, 0.70, 3000.0, 4500.0, 10.0, -3.0 }, // Clean    — Fender, scooped
            { 110.0, 650.0, 0.80, 2600.0, 3800.0, 12.0, 0.0 }, // Crunch   — Marshall/Vox
            { 120.0, 800.0, 0.90, 2800.0, 4000.0, 12.0, 2.0 }, // Lead     — the hump
            { 100.0, 700.0, 0.90, 3200.0, 4200.0, 14.0, -4.0 }, // Hi-gain — modern scoop
            { 60.0, 500.0, 0.70, 2200.0, 3000.0, 12.0, -2.0 }, // Bass     — contour
        };

        // [D-M-0305] §0.4's PASSIVE STACK per topology (`ToneNetwork`): C1 C2 C3 (treble, bass, mid caps) and
        // R1 R2 R3 R4 (treble, bass, mid pots, slope resistor). Clean is Yeh & Smith's own '59 Bassman (§1's
        // Fender scoop: treble up lowers the low mids); Crunch the JCM800 and Lead the plexi-era Marshall
        // (§2's mid-forward stack, a lighter scoop); Hi-gain the Mesa-style blackface variant with the 25 k mid
        // pot (§4.3's deepest scoop on a mid cut); Bass the blackface Twin's 250 k bass pot (§5's most bass
        // authority). Acoustic has none (§6.3's EQ is active, not a passive network).
        constexpr GampEffect::ToneNetwork kNetwork[GampEffect::kNumModels] = {
            { 250.0e-12, 20.0e-9, 20.0e-9, 250.0e3, 1.0e6, 25.0e3, 56.0e3 }, // Clean    — '59 Bassman 5F6-A
            { 470.0e-12, 22.0e-9, 22.0e-9, 220.0e3, 1.0e6, 22.0e3, 33.0e3 }, // Crunch   — JCM800
            { 500.0e-12, 22.0e-9, 22.0e-9, 250.0e3, 1.0e6, 25.0e3, 33.0e3 }, // Lead     — plexi Marshall
            { 250.0e-12, 100.0e-9, 47.0e-9, 250.0e3, 250.0e3, 25.0e3, 100.0e3 }, // Hi-gain — Mesa-style
            { 250.0e-12, 100.0e-9, 47.0e-9, 250.0e3, 250.0e3, 10.0e3, 100.0e3 }, // Bass  — blackface Twin
        };
        // The bass pot's audio taper, exp((p − 1)·k): k = 3.4 puts noon at 18 % of the track, a real log pot's.
        constexpr Real kBassTaper = 3.4;

        // Yeh & Smith's coefficients of H(s) = (b1 s + b2 s² + b3 s³) / (1 + a1 s + a2 s² + a3 s³) at pot positions
        // (l, m, t) = (bass, mid, treble). `b[0]` is the zero at DC, kept for the indexing.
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

        // A(s) = a3 (s + ρ)(s² + α s + β): an RC network's poles are REAL and negative, so the monic cubic has three
        // real roots (the trigonometric case); ρ is the fastest, α/β carry the other two. A double root (the
        // boundary of that case) is caught by the clamp. Deterministic, so the same pots give the same split —
        // which is what makes a correction exactly 0 at noon.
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
            // the fastest pole (most negative root) is the one-pole; the other two are the quadratic
            int f = 0;
            for (int k = 1; k < 3; ++k)
                if (roots[k] < roots[f])
                    f = k;
            const Real x = roots[(f + 1) % 3], y = roots[(f + 2) % 3];
            return { -roots[f], -(x + y), x * y };
        }

        // ======================== §0.6's SPEAKER SIM, AS DATA ========================
        // Four sections per cabinet, in §0.6's own order and inside §0.6's own ranges. What is
        // SPEC-DERIVED is the set of sections and the orderings the tests pin; which figure in
        // each range belongs to which box is the pick.
        //   * the 4×12 is the closed-back reference: the strongest LF resonance, the classic
        //     upper-mid presence peak and a 5 kHz top limit.
        //   * the 2×12 is OPEN-backed, so its LF resonance is lower AND weaker (an open box has
        //     no cabinet air spring to peak against) and its top reaches slightly further.
        //   * the 1×12 and 1×10 climb in LF resonance and lose weight as the cone shrinks — the
        //     1×10 is the thinnest and brightest of the five.
        //   * the 8×10 is §0.6's bass cab, and it is the one row §0.6 states outright: "bass cabs
        //     push the LP HIGHER and the LF resonance LOWER (15"/8×10)". Both are asserted.
        //   * the cone-breakup dip sits roughly half an octave UNDER each box's presence peak and
        //     is the narrowest section of the four. That gap is load-bearing rather than
        //     cosmetic: the peak is wider than the dip and +5 dB against its −5, so a notch
        //     placed inside the peak's skirt produces no net dip anywhere and could only be
        //     asserted by reading the table back (a measurement found exactly that at 1800 Hz
        //     against a 2400 Hz peak — the response there was a 1.4× BOOST).
        //   * `Direct` carries zeroes because it is never read — the stage early-returns.
        constexpr GampEffect::Cab kCab[GampEffect::kNumCabs] = {
            // lfHz, lfDb, lfQ,  presHz, presDb, presQ,  lpHz,  notchHz, notchDb, notchQ
            { 95.0, 4.0, 1.10, 2400.0, 5.0, 0.90, 5000.0, 1300.0, -5.0, 1.60 }, // 4×12
            { 85.0, 2.5, 0.80, 2000.0, 3.5, 0.80, 5500.0, 1100.0, -4.0, 1.40 }, // 2×12 open
            { 110.0, 3.0, 1.00, 2600.0, 4.0, 1.00, 5200.0, 1400.0, -4.5, 1.50 }, // 1×12
            { 140.0, 2.0, 1.00, 3200.0, 5.0, 1.10, 6000.0, 1700.0, -4.0, 1.60 }, // 1×10
            { 60.0, 5.0, 0.90, 1500.0, 2.0, 0.70, 7000.0, 800.0, -3.0, 1.20 }, // 8×10 bass
            { 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 }, // Direct — bypassed
        };

        // …and the three microphones, as the three things a mic does (see the header). §0.6 asks
        // only that the mic be CAPTURED; the character of each is the pick, and the orderings the
        // tests pin are the ones every engineer would recognise:
        //   Dynamic   — a moving-coil's upper-presence peak and its proximity weight; the
        //               reference reach (`lpScale` exactly 1).
        //   Condenser — flatter and further: an air peak an octave up and a top that reaches
        //               ~35 % higher, with no proximity lift.
        //   Ribbon    — the dark one: body rather than presence, a top that stops ~25 % SHORT of
        //               the cab's own limit, and the most low-end weight.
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

    std::complex<Real> GampEffect::toneNetworkResponse (const Model m, const Real bassPercent, const Real midPercent, const Real treblePercent, const Real hz) noexcept
    {
        const ToneNetwork* n = toneNetworkFor (m);
        if (n == nullptr)
            return { 1.0, 0.0 };
        // The pots as the hot path holds them (float), so noon here IS the hot path's noon.
        const auto pots = [] (Real b, Real mid, Real t, Real (&out)[3]) {
            out[0] = static_cast<Real> (static_cast<float> (bassPot (b)));
            out[1] = static_cast<Real> (static_cast<float> (linearPot (mid)));
            out[2] = static_cast<Real> (static_cast<float> (linearPot (t)));
        };
        const std::complex<Real> s (0.0, 6.283185307179586 * hz);
        const auto h = [&] (const Real (&p)[3]) {
            Real b[4], a[4];
            networkPolys (*n, p[0], p[1], p[2], b, a);
            return (b[1] * s + b[2] * s * s + b[3] * s * s * s) / (a[0] + a[1] * s + a[2] * s * s + a[3] * s * s * s);
        };
        Real at[3], noon[3];
        pots (bassPercent, midPercent, treblePercent, at);
        pots (kToneNoonPercent, kToneNoonPercent, kToneNoonPercent, noon);
        if (at[0] == noon[0] && at[1] == noon[1] && at[2] == noon[2])
            return { 1.0, 0.0 }; // exactly, as the hot path is (a complex division of equals is not)
        return h (at) / h (noon);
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

    //--------------------------------------------------------------------------
    // The conversion laws. See the header for WHY each one is shaped this way.
    //--------------------------------------------------------------------------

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
        // `!(db > kSilenceDb)` rather than `db <= kSilenceDb` so the row's own −∞ rail AND a NaN
        // both land on real silence instead of a denormal or a propagated NaN.
        if (!(db > kSilenceDb))
            return 0.0f;
        return static_cast<float> (std::pow (10.0, clampD (db, kSilenceDb, kMaxGainDb) / 20.0));
    }

    float GampEffect::bandGainForPercent (const Real percent, const Real rangeDb, const Real offsetDb) noexcept
    {
        const Real p = clampD (percent, 0.0, kTonePercentMax);
        // NOON IS EXACTLY UNITY when there is no baseline tilt: `p/50 − 1` is exactly 0 at 50,
        // `0 · range + 0` is exactly 0, and `pow(10, 0)` is exactly 1 — so the section it feeds
        // is bit-exactly transparent rather than nearly so.
        const Real db = (p / kToneNoonPercent - 1.0) * rangeDb + offsetDb;
        return static_cast<float> (std::pow (10.0, db / 20.0));
    }

    //--------------------------------------------------------------------------
    // Lifecycle
    //--------------------------------------------------------------------------

    void GampEffect::prepare (const Real sampleRate)
    {
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
        // [leaf 4] The sag detector: §0.5's droop follows the current the amp delivers, a PEAK reading.
        sag_.prepare (sampleRate_);
        // …so `refresh` re-prepares (and CLEARS) every filter, and the glides snap: nothing sounds yet.
        preparedRate_ = 0.0;
        fresh_ = true;

        // …which also primes the shapers to the model's bias point, because the bias it resolves
        // differs from the zero this object was constructed with.
        refresh();
        prepared_ = true;
    }

    void GampEffect::reset() noexcept
    {
        // AUDIO thread (the chain's §DSP D6 hard-switch flush).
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
        ch_.xoverT1 = 1.0; // (at rest it stands in the middle of the band)
        // [leaf 4] …and the rail, which is state too: a follower still holding a loud passage
        // would leave the amp compressed after the flush. RT-safe.
        sagEnv_ = 0.0;
        lastOut_ = 0.0f;
        rail_ = 1.0f;
        // …and every glide lands: after the hard-switch flush there is no note to click.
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
        // THE IDLE OPERATING POINT, and it is physics rather than a test convenience: §0.3's
        // stage sits at its grid bias at rest, so the shaper's one-sample memory must hold the
        // bias and not zero. `AdaaSoftClip` is an ANTIDERIVATIVE shaper — its output is the
        // average of the curve ACROSS the sample interval — so a cold state (x[n−1] = 0)
        // followed by a first input of `bias` reads `F1(bias)/bias`, exactly HALF of
        // `shape(bias)` for a small bias, and `stage`'s constant subtraction then leaves a
        // one-sample −0.1 spike out of pure silence. One discarded evaluation at the bias
        // removes it, and after it a DC-silent input maps to EXACTLY zero at every stage.
        for (AdaaSoftClip& clip : ch_.clip)
            (void) clip.processSample (static_cast<float> (bias_));
    }

    //--------------------------------------------------------------------------
    // The audio path
    //--------------------------------------------------------------------------

    // FIREFORK: each of these takes the whole run of samples through one stage, so a stage's numbers stand in registers for all of it.
    // Sample by sample through the lot, as upstream does it, a quarter of the instructions were calls and state fetched and put back.

    void GampEffect::stage (const int s, float* x, const int n, const Slope gain) noexcept
    {
        // ONE §0.3 gain stage: "apply a DC offset, pass through soft-clip, REMOVE DC", between the coupling cap (what a stage
        // distorts is what survived its high-pass, §4.2) and the plate's roll-off. The removal is local, `− shape(bias)`:
        // silence in is EXACTLY silence out, or the bias of a cold cascade would come out as a thump.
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
        // [leaf 5] §5.1's LR4 crossover: two Butterworth sections to a half, and the first of both halves is one filter.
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
        // The bell carries the model's noon `midOffsetDb`; then [D-M-0305] the pots act through the stack, H(l, m, t) / H(noon):
        // three sections in series, every correction exactly 0 and both gains exactly 1 at noon.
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
        // [leaf 4] §0.5's push-pull pair inside the B+ rail. The rail scales the clip's input DOWN and its output back UP, so the droop is
        // a HEADROOM change and not a volume change. It follows the PREVIOUS output, which is why this is the one stage that can't be parted.
        AdaaSoftClip clip = ch_.power;
        TapSvf::Held flux = ch_.xfmrFlux.hold();
        const Real atk = sag_.attackCoefficient(), rel = sag_.releaseCoefficient();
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
            // [D-M-0304] §0.5's CROSSOVER: the DEVIATION from the straight line, D(u) = depth·w·u·(1 − u²)³ inside the band, through
            // first-order ADAA. Its antiderivative is a polynomial, so between two samples inside the band the divided difference is one too;
            // both outside it is 0 (D is odd: its mean over the whole band is 0).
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
            // [D-M-0304] §0.5's OUTPUT TRANSFORMER: the core flux, and e(φ) = φ − S(gφ)/g, the part of it the core could not carry:
            // u⁹/(9g) under the knee (computed directly, no cancellation), everything past ±8/(9g) above it.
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
        // S1 — N'(s) / N'_noon(s), N' = b1 + b2 s + b3 s², over the SVF at the noon zeros (ω1² = b1n/b3n): written
        // c0·x + c1·bp + c2·lp with hp = x − k·bp − lp folded in, each difference formed so it is exactly 0 at noon.
        const Real w1 = std::sqrt (netB1n_ / netB3n_);
        netC0_ = static_cast<float> (b[3] / netB3n_);
        netC1_ = static_cast<float> ((b[2] * netB3n_ - b[3] * netB2n_) / (netB3n_ * netB3n_ * w1));
        netC2_ = static_cast<float> ((b[1] * netB3n_ - b[3] * netB1n_) / (netB1n_ * netB3n_));
        // S2/S3 — A_noon(s) / A(s), split at the fastest pole.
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
        // §0.6's roster ends in a DI, which never met a speaker: settled on it the whole stage is a bit-exact bypass, MIC INCLUDED (see the
        // header). [D-M-0513] Mid-switch the box's share `mix` crossfades the stage against its input.
        float dry[kMaxRun];
        const bool part = mix.from != 1.0f || mix.by != 0.0f;
        if (part)
            std::copy_n (x, n, dry);
        {
            // The cab's three peaks/dips are summed over the SAME input, so each one's gain is exact at its own centre.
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
        // …then the MIC's own bell and weight, in SERIES with them: the mic is a second transducer downstream of the speaker. …and last,
        // §0.6's steep top limit, AFTER every peak that could add fizz: two cascaded 2-pole sections = 24 dB/oct.
        {
            TapSvf::Held b = ch_.micBell.hold(), w = ch_.micShelf.hold(), t = ch_.cabLp1.hold();
            const TapSvf::Held t2 = ch_.cabLp2.hold();
            Real u1 = t2.s1, u2 = t2.s2; // (the second is the first's twin: one set of coefficients)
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
            // While something glides the run is short: its levels are drawn as lines, its filters stand still for so long.
            const int n = std::min (numSamples - at, gliding_ ? kResolveEvery : kMaxRun);
            const float in0 = gPre_.cur, out0 = gOut_.cur, mix0 = gCabMix_.cur;
            if (gliding_)
                advanceGlides (n);
            const float per = 1.0f / static_cast<float> (n);
            const auto line = [per] (const float from, const Glide& g) { return Slope { from, (g.cur - from) * per }; };
            run (x + at, n, line (in0, gPre_), line (out0, gOut_), line (mix0, gCabMix_));
            at += n;
        }
        fresh_ = false; // a note may be sounding from here on: edits glide
    }

    void GampEffect::run (float* x, const int n, const Slope pre, const Slope out, const Slope mix) noexcept
    {
        const int stages = voicingFor (model_).stages;
        const Slope inter { stageGain_, 0.0f };
        if (model_ == Model::Bass)
        {
            // [leaf 5] §5.1's band split: only the HIGH band is driven (§5.3 gives it the `gain` row too, or the low band would meet
            // the power amp's knee), and the tone stack and the power amp come after the recombine.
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
                    tone (x, n); // [leaf 2] §0.4's position: after the first gain stage, "so it shapes what feeds later gain"
            }
        powerAmp (x, n);
        {
            // §0.7's DC blocker, [leaf 2] §0.5's presence (the NFB high shelf, AFTER the power amp), and the level.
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
        // [leaf 3] §0.6's speaker + mic, last in the chain.
        if (mix.from != 0.0f || mix.by != 0.0f)
            cabinet (x, n, mix);
    }

    //--------------------------------------------------------------------------
    // Control rate
    //--------------------------------------------------------------------------

    DBOY_COLD void GampEffect::advanceGlides (const int n) noexcept
    {
        // (each puts its filters right by itself: a DRIVE that glides moves no filter)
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
        // …and presence, which §0.5 puts after the power amp.
        ch_.presenceSvf.setCutoff (sampleRate_, static_cast<float> (tn.presenceHz), kShelfQ);
        midK_ = static_cast<float> (ch_.midSvf.dampingK());
        // [D-M-0305] …and the network's NOON, from the pots exactly as the glides will hold them (float), so a pot
        // that lands on noon reproduces these doubles and every correction is exactly 0.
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
        // [leaf 5] §5.1's crossover: Butterworth per section, cascaded, the LR4 construction, so each half is 24 dB/oct and the two sum
        // to an allpass (flat in MAGNITUDE, phase rotated).
        ch_.xover1.setCutoff (sampleRate_, static_cast<float> (kBassXoverHz), kShelfQ);
        ch_.xoverLo2.setCutoff (sampleRate_, static_cast<float> (kBassXoverHz), kShelfQ);
        ch_.xoverHi2.setCutoff (sampleRate_, static_cast<float> (kBassXoverHz), kShelfQ);
        // the first of its filters puts out both halves
        ch_.xover1.mixHigh (0.0, 1.0);
        const TapSvf::Held top = ch_.xover1.hold();
        xoverTopIn_ = top.c0;
        xoverTopBp_ = top.c1;
        xoverTopLp_ = top.c2;
        ch_.xover1.mix (0.0, 0.0, 1.0);
        ch_.xoverLo2.mix (0.0, 0.0, 1.0);
        ch_.xoverHi2.mixHigh (0.0, 1.0);
        // [leaf 4] §0.5's power amp, from the same table.
        powerDrive_ = gainForDb (v.powerDriveDb);
        sagAmount_ = static_cast<float> (clampD (v.sagAmount, 0.0, 0.9));
        sag_.setAttackMs (static_cast<float> (v.sagAttackMs));
        sag_.setReleaseMs (static_cast<float> (v.sagReleaseMs));
        // [D-M-0304] …and its two colours, the flux band-pass: Q = ½ makes it two coincident real poles, and `k·bp` unity at the
        // corner.
        xfmrDrive_ = static_cast<float> (v.xfmrDrive);
        xfmrInvDrive_ = 1.0f / xfmrDrive_;
        xoverDepth_ = static_cast<float> (v.xoverDepth);
        ch_.xfmrFlux.setCutoff (sampleRate_, static_cast<float> (kXfmrFluxHz), 0.5f);
        // `k·bp` is unity at the corner and 2w/(1+w²) at w = f/fc; dividing that out at the low-E
        // reference makes φ READ AS AMPLITUDE there, so `xfmrDrive` is 1/(the low-E level at the knee).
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
        // The clip's answer to the bias ALONE — subtracted per stage so silence stays silence
        // (see `stage`). Exact for the ADAA shaper too: at a constant input its divided
        // difference degenerates to `shape` of the midpoint, which is `shape(bias)`.
        biasOffset_ = static_cast<float> (AdaaSoftClip::shape (bias_));
        // …and when the bias MOVES, the shapers' memory has to move with it, or the first sample
        // after the edit reads a divided difference across the bias STEP and the constant
        // subtraction above leaves a spike (that is the same defect `primeClips` exists for,
        // arriving through a model switch instead of a cold start). Gated on the change, because
        // priming is a write to audio state and `gain`/`level`/`mix` edits must not perturb it —
        // only a `model` edit moves the operating point.
        if (bias_ != previousBias)
            primeClips();

        // What only the model and the rate decide is worked out when one of them moves; a knob leaves it.
        if (sampleRate_ != preparedRate_ || model_ != cornerModel_)
            applyModel();
        const Tone& tn = toneFor (model_);
        // [D-M-0305] The three rows drive the passive stack (`resolveNetwork`, below); the bell holds the model's `midOffsetDb`.
        midGain_ = bandGainForPercent (kToneNoonPercent, tn.rangeDb, tn.midOffsetDb);
        presenceGain_ = bandGainForPercent (presencePercent_, tn.rangeDb);

        // [leaf 3] §0.6's cascade, at BASE rate. The two tables MULTIPLY in exactly one place —
        // the top limit — which is what makes the mic a modifier rather than a second cabinet.
        // [D-M-0513] `Direct` keeps the last real box's coefficients, so a switch to it fades that box out.
        if (cab_ != Cabinet::Direct)
            voicedCab_ = cab_;
        const Cab& cb = cabFor (voicedCab_);
        const Mic& mc = micFor (mic_);
        // …and a box switched in from a SETTLED `Direct` starts from rest: its filters were not run while
        // the stage was out, so their state is whatever the last box left, seconds ago.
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
        // [D-M-0513] The five moving corners. Butterworth per LP section, so the CASCADE of two is
        // maximally flat in its passband and 24 dB/oct beyond — the "natural top limit" §0.6 asks
        // for, not a resonant wall. Nothing sounding through them (before the first block, a model
        // edit's snap, or the stage settled out on `Direct`) and they SNAP; on a sounding note they
        // glide from the corners in force (see the header). An unchanged re-push lets a glide run on.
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
        // [D-M-0513] The bells' `k` = 1/Q at the TARGET corners (the filters may still be gliding toward them).
        const auto kAt = [] (const Corner& k) { return static_cast<float> (1.0 / static_cast<Real> (k.q)); };
        cabLfK_ = kAt (corners[0]);
        cabPresK_ = kAt (corners[1]);
        cabNotchK_ = kAt (corners[2]);
        micBellK_ = kAt (corners[4]);

        // `level` and the per-model makeup are both plain dB, so they add before the one
        // conversion — and a `level` of −∞ (the row's plain 0) still lands on exact silence
        // because `gainForDb`'s silence rail is checked on the SUM.
        outGain_ = gainForDb (levelDb_ + v.makeupDb);

        // THE GLIDES. Every gain the hot path multiplies by moves to its new value over `kGlideMs`
        // (linear, landing EXACTLY on the target) rather than stepping — a stepped band gain on a
        // sounding note is a click. Each is the coefficient AS THE HOT PATH USES IT (`k·(A − 1)`,
        // not `A`), so a glide that has landed is bit-for-bit the old arithmetic. Before the first
        // block after `prepare`/`reset` there is no note to click, so they SNAP (which keeps a
        // configure-then-render bit-identical to the old path).
        const int glideLen = std::max (1, static_cast<int> (std::lround (kGlideMs * 0.001 * sampleRate_)));
        // …and a MODEL edit snaps them too: it swaps the whole gain structure, so a glide would walk one voicing's
        // pre-gain through another's cascade.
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
        glideTo (gCabMix_, cab_ == Cabinet::Direct ? 0.0f : 1.0f); // [D-M-0513]
        // [D-M-0305] the pots, which the network re-resolves from while they move.
        glideTo (gNetBass_, static_cast<float> (bassPot (bassPercent_)));
        glideTo (gNetMid_, static_cast<float> (linearPot (midPercent_)));
        glideTo (gNetTreble_, static_cast<float> (linearPot (treblePercent_)));
        gliding_ = cornerLeft_ > 0 || gNetBass_.left > 0 || gNetMid_.left > 0 || gNetTreble_.left > 0;
        for (const Glide* g : glides())
            gliding_ = gliding_ || g->left > 0;
        // What glides puts its own filters right as it goes (`advanceGlides`); only what landed at once is left to do here.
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
        // the cab's three peaks and dips stand side by side: one of them carries the sound itself
        ch_.cabLf.mix (1.0, gCabLf_.cur, 0.0);
        ch_.cabPres.mix (0.0, gCabPres_.cur, 0.0);
        ch_.cabNotch.mix (0.0, gCabNotch_.cur, 0.0);
        ch_.micBell.mix (1.0, gMicBell_.cur, 0.0);
        ch_.micShelf.mix (1.0, 0.0, gMicShelf_.cur);
        ch_.cabLp1.mix (0.0, 0.0, 1.0);
    }
}
