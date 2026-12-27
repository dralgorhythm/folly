#pragma once

#include <nemesis/dsp/Real.h>
#include <nemesis/dsp/OnePole.h>
#include <nemesis/dsp/Svf.h>
#include <nemesis/dsp/TapSvf.h>
#include <nemesis/dsp/Waveshaper.h>

#include <array>
#include <cstdint>

namespace nemesis::dsp
{
    // The AMP effect's guitar or bass amp. From CATHODE (see THIRD_PARTY_NOTICES.md), changed here: one channel, at the sample rate, wet only.
    // FxAmp calls all of it but prepare() from the audio interrupt: nothing here may allocate or lock.
    //
    //   in → preamp: stages × (coupling HP → gain → + bias → soft clip → − shape(bias) → plate LP), the tone stack after the first of them
    //      → power amp (crossover, push-pull clip under a sagging rail, transformer) → DC block → presence → level → cabinet and mic
    //
    // Bass differs: only the band over kBassXoverHz goes through the preamp; the low band joins again before the tone stack.
    //
    // What looks odd and is meant:
    //   - The clip is odd, so it makes odd harmonics only. The bias is what adds the even ones.
    //   - Lows are taken out before each stage distorts them, so the coupling corner climbs with a model's gain (12 to 220 Hz).
    //   - The band split is LR4: 24 dB/oct a side, the two sum to an allpass. Not `x − lp`: at 60 Hz the low-pass's phase would leave
    //     0.65 of the note in the high band, against 49 dB down here.
    //   - The rail divides the clip's input as well as scaling its output, so sag takes headroom and not volume.
    //   - Presence comes after the power amp: it stands for the negative feedback round it.
    //   - The cabinet is filters, not an impulse response. `Direct` passes the mic by too, bit for bit.
    //
    // THE POWER AMP, w = kXoverWidth, g = xfmrDrive:
    //   rail = 1 − sagAmount · env(|previous output|), never under kMinRail
    //   v = x · powerDrive / rail
    //   v −= xoverDepth · v · (1 − (v/w)²)³  for |v| < w     the class-AB crossover: the slope at zero is 1 − xoverDepth
    //   z = rail · clip(v)
    //   φ = n · k · bp(z) at kXfmrFluxHz, Q = ½              the transformer's core flux
    //   y = z − e(φ),  e(φ) = φ − S(g·φ)/g,  S(u) = u − u⁹/9, ±8/9 from |u| = 1 on
    // Flux is the integral of the voltage, so a low note drives the core harder (|φ| ∝ 1/f). A band-pass stands in for the integral, so that
    // an offset can't park the core in saturation. n makes a sine at kXfmrRefHz read as its own amplitude. The knee is ninth-order so that
    // e is −50 dB at half of it: ordinary levels stay clean. The crossover needs ADAA too: a loud note is through the band within a sample.
    class GampEffect
    {
    public:
        // The order of kVoicing's, kTone's and kNetwork's rows.
        enum class Model : std::uint8_t {
            Clean = 0,
            Crunch,
            Lead,
            HiGain,
            Bass
        };
        static constexpr int kNumModels = 5;

        // A model's gain structure. The values are picks, free to be tuned.
        struct Voicing
        {
            int stages;
            Real gainOffsetDb; // added to the gain knob
            Real stageGainDb; // at every stage after the first
            Real bias; // the grid's offset at rest
            Real interHpHz; // the coupling cap before each stage
            Real stageLpHz; // the plate load after each stage
            Real makeupDb; // brings the models to one loudness (see kVoicing)
            Real powerDriveDb;
            Real sagAmount; // how far the rail droops at full level, 0 to 1
            Real sagAttackMs;
            Real sagReleaseMs;
            Real xfmrDrive; // g, 1/(core flux at the knee). Never 0: it is divided by
            Real xoverDepth; // 0 = no crossover
        };

        [[nodiscard]] static const Voicing& voicingFor (Model m) noexcept;

        // The tone stack's bell and the presence shelf. AmpLite reads the bell and rangeDb too.
        struct Tone
        {
            Real bassHz; // the low shelf's corner; nothing reads it here
            Real midHz; // the bell's centre
            Real midQ;
            Real trebleHz; // the high shelf's corner; nothing reads it here
            Real presenceHz;
            Real rangeDb; // ± what a knob does about noon
            Real midOffsetDb; // the bell's gain at noon
        };

        [[nodiscard]] static const Tone& toneFor (Model m) noexcept;

        // The bass, mid and treble knobs: the passive network of a real amp, where every knob moves every coefficient (treble up lowers the low
        // mids). Transfer function: Yeh & Smith, "Discretization of the '59 Fender Bassman Tone Stack", DAFx-06.
        // It runs as H(l, m, t) / H(noon), so at noon it is transparent bit for bit and a model's own colour stays with midOffsetDb and the makeup.
        // The two share the zero at DC, which cancels, or the ratio would not be stable.
        struct ToneNetwork
        {
            Real c1, c2, c3; // F: treble, bass, mid caps
            Real r1, r2, r3, r4; // Ω: treble, bass, mid pots, slope resistor
        };
        [[nodiscard]] static const ToneNetwork* toneNetworkFor (Model m) noexcept;
        // Knob percent to pot position, 0 to 1. The bass pot is audio taper and never reaches 0, where the cubic's leading term would vanish.
        [[nodiscard]] static Real bassPot (Real percent) noexcept;
        [[nodiscard]] static Real linearPot (Real percent) noexcept;

        // The order of kCab's rows.
        enum class Cabinet : std::uint8_t {
            Quad12 = 0, // 4×12, closed back
            Dual12, // 2×12, open back
            Single12,
            Single10,
            Octal10, // 8×10, the bass cab
            Direct // no speaker and no mic: a bypass
        };
        static constexpr int kNumCabs = 6;

        // The order of kMic's rows.
        enum class Microphone : std::uint8_t {
            Dynamic = 0,
            Condenser,
            Ribbon
        };
        static constexpr int kNumMics = 3;

        // A speaker as four sections: three bells side by side, then a 24 dB/oct low-pass.
        struct Cab
        {
            Real lfHz, lfDb, lfQ; // the low resonance
            Real presHz, presDb, presQ; // the broad presence peak
            Real lpHz; // the top limit
            Real notchHz, notchDb, notchQ; // the dip where the cone breaks up
        };

        // A mic changes any cabinet the same three ways.
        struct Mic
        {
            Real bellHz, bellDb, bellQ;
            Real lpScale; // times the cabinet's lpHz
            Real lowShelfDb; // at kMicShelfHz
        };

        [[nodiscard]] static const Cab& cabFor (Cabinet c) noexcept;
        [[nodiscard]] static const Mic& micFor (Microphone m) noexcept;

        void prepare (Real sampleRate);
        void reset() noexcept;
        // In place, any length.
        void process (float* x, int numSamples) noexcept;

        // All the knobs in one refresh. dB; percent, 50 = noon. Audio interrupt: what moved glides over kGlideMs, a new model steps
        // (the caller fades round it), and before the first process() everything lands at once.
        void setVoicing (int model, float gainDb, float bassPct, float midPct, float treblePct, float presencePct, int cab, float levelDb) noexcept
        {
            model_ = static_cast<Model> (model < 0 ? 0 : (model >= kNumModels ? kNumModels - 1 : model));
            gainDb_ = static_cast<Real> (gainDb);
            bassPercent_ = static_cast<Real> (bassPct);
            midPercent_ = static_cast<Real> (midPct);
            treblePercent_ = static_cast<Real> (treblePct);
            presencePercent_ = static_cast<Real> (presencePct);
            cab_ = static_cast<Cabinet> (cab < 0 ? 0 : (cab >= kNumCabs ? kNumCabs - 1 : cab));
            levelDb_ = static_cast<Real> (levelDb);
            refresh();
        }
        // The conversion laws. They clamp what is out of range.

        // The knob's dB plus the model's gainOffsetDb, as a linear gain.
        [[nodiscard]] static float preGainFor (Model m, Real gainDb) noexcept;

        [[nodiscard]] static float stageGainFor (Model m) noexcept;

        // Exactly 0 at kSilenceDb and below: no denormal.
        [[nodiscard]] static float gainForDb (Real db) noexcept;

        // Exactly 1 at 50 % with no offset. A section is `x + (A − 1)·tap`, so there it changes nothing.
        [[nodiscard]] static float bandGainForPercent (Real percent, Real rangeDb, Real offsetDb = 0.0) noexcept;

        static constexpr Real kGainDbMax = 36.0;
        static constexpr Real kTonePercentMax = 100.0;
        static constexpr Real kToneNoonPercent = 50.0;
        static constexpr Real kBassXoverHz = 250.0;
        static constexpr Real kXfmrFluxHz = 15.0; // above it the core's flux is the integral of the voltage
        static constexpr Real kXfmrRefHz = 41.2; // a bass's low E: where flux reads as amplitude
        static constexpr Real kXoverWidth = 0.005; // in the clip's units, where its knee is 1

        static constexpr Real kMicShelfHz = 150.0;
        static constexpr Real kSilenceDb = -120.0;

    private:
        static constexpr int kMaxStages = 4;
        static constexpr int kMaxRun = 64; // samples through one stage before the next takes them

        struct Channel
        {
            AdaaSoftClip clip[kMaxStages];
            OnePole couple[kMaxStages]; // the HP before each stage
            OnePole plate[kMaxStages]; // the LP after each stage
            OnePole dcBlock;
            AdaaSoftClip power;
            TapSvf midSvf; // the bell
            // The network's noon zeros, two of its poles, and the third.
            TapSvf netZero;
            TapSvf netPole;
            Real netLp = 0.0;
            TapSvf presenceSvf;
            TapSvf cabLf;
            TapSvf cabPres;
            TapSvf cabNotch;
            TapSvf cabLp1;
            TapSvf cabLp2;
            TapSvf micBell;
            TapSvf micShelf;
            // The band split: the first section of both halves, then each half's second.
            TapSvf xover1;
            TapSvf xoverLo2;
            TapSvf xoverHi2;
            TapSvf xfmrFlux;
            // Where the last sample stood in the crossover's band, u, and 1 − u² there (0 outside the band).
            Real xoverU1 = 0.0;
            Real xoverT1 = 1.0;
        };
        [[nodiscard]] std::array<TapSvf*, 15> filters() noexcept
        {
            return { &ch_.midSvf, &ch_.netZero, &ch_.netPole, &ch_.presenceSvf, &ch_.cabLf, &ch_.cabPres, &ch_.cabNotch, &ch_.cabLp1, &ch_.cabLp2,
                &ch_.micBell, &ch_.micShelf, &ch_.xover1, &ch_.xoverLo2, &ch_.xoverHi2, &ch_.xfmrFlux };
        }
        // A level over a run of samples: sample i has from + by * (i + 1).
        struct Slope
        {
            float from, by;
        };

        // Works every coefficient out again from the knobs.
        void refresh() noexcept;
        // Puts the clips' one-sample memory at the bias (see the definition).
        void primeClips() noexcept;
        // Each takes the whole run, in the order of the chain.
        void run (float* x, int n, Slope pre, Slope out, Slope mix) noexcept;
        void split (float* x, float* low, int n) noexcept; // the high band stays in x
        void stage (int s, float* x, int n, Slope gain) noexcept;
        void tone (float* x, int n) noexcept;
        void powerAmp (float* x, int n) noexcept;
        void cabinet (float* x, int n, Slope mix) noexcept;
        // Works the network out at these pot positions: a cubic's roots and two `tan`s.
        void resolveNetwork (float l, float m, float t) noexcept;
        void applyModel() noexcept; // what no knob moves: the model's own corners, power amp and noon
        // Call these after a corner or a gain of the tone's or the cabinet's filters has moved.
        void mixTone() noexcept;
        void mixCab() noexcept;
        Channel ch_;

        bool prepared_ = false;
        Real sampleRate_ = 48000.0;

        // The knobs, dB and percent.
        Model model_ = Model::Crunch;
        Real gainDb_ = 15.30708661417323;
        Real levelDb_ = -3.0288285575247342;
        Real bassPercent_ = 48.818897637795274;
        Real midPercent_ = 40.94488188976378;
        Real treblePercent_ = 47.24409448818898;
        Real presencePercent_ = 36.22047244094488;
        Cabinet cab_ = Cabinet::Quad12;
        Microphone mic_ = Microphone::Dynamic;
        // The last real cabinet, never `Direct`: the filters hold it, so that a switch to `Direct` can fade it out.
        Cabinet voicedCab_ = Cabinet::Quad12;

        float preGain_ = 1.0f;
        float stageGain_ = 1.0f;
        Real bias_ = 0.0;
        // What the clip makes of the bias alone. Taken off after each stage, so silence in is exactly silence out.
        float biasOffset_ = 0.0f;
        // Gains, and a bell's k = 1/Q. Exactly 1 changes nothing.
        float midGain_ = 1.0f;
        float midK_ = 1.0f;
        float presenceGain_ = 1.0f;
        float cabLfGain_ = 1.0f, cabLfK_ = 1.0f;
        float cabPresGain_ = 1.0f, cabPresK_ = 1.0f;
        float cabNotchGain_ = 1.0f, cabNotchK_ = 1.0f;
        float micBellGain_ = 1.0f, micBellK_ = 1.0f;
        float micShelfGain_ = 1.0f;
        // The rail's follower. It follows the previous output.
        Real sagAttack_ = 0.0, sagRelease_ = 0.0;
        Real sagEnv_ = 0.0;
        float lastOut_ = 0.0f;
        float rail_ = 1.0f;
        float powerDrive_ = 1.0f;
        float sagAmount_ = 0.0f;
        float xfmrDrive_ = 1.0f; // g
        float xfmrInvDrive_ = 1.0f; // 1/g: the loop doesn't divide
        float xfmrK_ = 2.0f; // makes the flux read as amplitude at kXfmrRefHz
        float xoverDepth_ = 0.0f;
        // The rate the filters were last reset for. 0 = never.
        Real preparedRate_ = 0.0;

        // A knob moved on a sounding note moves each gain in a line over kGlideMs and lands exactly on its target: a step would click.
        // fresh_: nothing has sounded since prepare() or reset(), so knobs land at once.
        static constexpr Real kGlideMs = 10.0;
        static constexpr int kResolveEvery = 8; // samples between new filter coefficients in a glide
        struct Glide
        {
            float cur = 0.0f;
            float target = 0.0f;
            float step = 0.0f;
            int left = 0;
            void snap (float t) noexcept
            {
                cur = t;
                target = t;
                left = 0;
            }
            void moveTo (float t, int n) noexcept
            {
                if (t == target)
                    return; // sent again unchanged: no glide
                target = t;
                left = n;
                step = (t - cur) / static_cast<float> (n);
            }
            bool advance (int n) noexcept
            {
                if (left == 0)
                    return false;
                left = left > n ? left - n : 0;
                cur = left == 0 ? target : cur + step * static_cast<float> (n);
                return true;
            }
        };
        Glide gPre_, gMid_, gPresence_, gCabLf_, gCabPres_, gCabNotch_, gMicBell_, gMicShelf_, gOut_;
        Glide gCabMix_; // the cabinet's share: 1 a cabinet, 0 `Direct`, between them in a switch
        // The pot positions. While they glide the network is worked out again every kResolveEvery samples.
        Glide gNetBass_, gNetMid_, gNetTreble_;
        // The network's ratio: `c0·x + c1·bp + c2·lp` over the noon zeros, `x + d1·bp + d2·lp` over two poles, `x + e·lp` over the third, then
        // the gain. At noon each correction is exactly 0, and c0 and the gain exactly 1.
        float netC0_ = 1.0f, netC1_ = 0.0f, netC2_ = 0.0f, netD1_ = 0.0f, netD2_ = 0.0f, netE_ = 0.0f, netGain_ = 1.0f;
        Real xoverTopIn_ = 0.0, xoverTopBp_ = 0.0, xoverTopLp_ = 0.0; // the crossover's first filter, its high half
        Real netG_ = 0.0; // the one-pole's g / (1 + g)
        // The model's noon, which the corrections are taken against.
        Real netB1n_ = 1.0, netB2n_ = 0.0, netB3n_ = 1.0, netA3n_ = 1.0, netRhoN_ = 1.0, netAlphaN_ = 0.0, netBetaN_ = 1.0;
        bool gliding_ = false;
        bool fresh_ = true;
        Model cornerModel_ = Model::Crunch; // the model applyModel() last ran for
        Model glideModel_ = Model::Crunch; // the model the glides were last worked out for
        [[nodiscard]] std::array<Glide*, 10> glides() noexcept
        {
            return { &gPre_, &gMid_, &gPresence_, &gCabLf_, &gCabPres_, &gCabNotch_, &gMicBell_, &gMicShelf_, &gOut_, &gCabMix_ };
        }
        void advanceGlides (int n) noexcept;
        // The cabinet's and mic's corners glide too, Hz geometrically and Q in a line: a stepped corner kinks the wave.
        // A new target in mid-glide starts from the corners in force. While cornerLeft_ > 0, every kResolveEvery samples cost an `exp` and a `tan`
        // per section.
        struct Corner
        {
            float hz = 1000.0f;
            float q = 0.70710678f;
            bool operator== (const Corner& o) const noexcept { return hz == o.hz && q == o.q; }
        };
        static constexpr int kCorners = 5; // cabLf, cabPres, cabNotch, cabLp (both sections), micBell
        using Corners = std::array<Corner, kCorners>;
        Corners cornerFrom_ {}, cornerTo_ {};
        std::array<Real, kCorners> cornerLnRatio_ {}; // ln(to.hz / from.hz)
        int cornerLeft_ = 0, cornerLen_ = 1;
        [[nodiscard]] Corners cornersInForce() const noexcept;
        void applyCorners (const Corners& k) noexcept;
        // The clip's input is divided by the rail, so it must stay well above 0.
        static constexpr float kMinRail = 0.25f;
        // The level knob with the model's makeup.
        float outGain_ = 1.0f;
    };
}
