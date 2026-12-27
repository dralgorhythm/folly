#pragma once

#include <nemesis/dsp/Real.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace nemesis::dsp
{
    // The FDN reverb HALL runs on: mono in, a wet stereo pair out. From CATHODE (see THIRD_PARTY_NOTICES.md), changed here.
    //
    //   in → HP → LP → pre-delay → Schroeder allpasses → M delay lines (Jot's network) → tonal correction → L, R
    //   each line: read → tap → damping → DC block → gain → the mix over all lines → written back with the input
    //
    // The mix is unitary, so the decay is set by the lines' gains and damping alone.
    // prepare() allocates and fixes the number of lines: never from the interrupt, nor while it may run this. Setters only store.
    // resolveControls() does the libm work, from the sample loop at a chunk's boundary and only after a setter; the rest of the loop calls no libm and allocates nothing.
    class ReverbCore
    {
    public:
        // Householder `A = I − (2/M)·u·uᵀ` is one running sum whatever M is; Hadamard is an M·log2(M) butterfly and mixes more diffusely.
        enum class Mixing : std::uint8_t {
            Householder = 0,
            Hadamard = 1
        };

        struct Stereo
        {
            float l = 0.0f;
            float r = 0.0f;
        };

        static constexpr int kMaxLines = 16;
        static constexpr int kMaxDiffusers = 6;

        // A linear read's nearer neighbour must be written already, and the write comes after the read.
        static constexpr Real kMinLineDelaySamples = 2.0;

        // Room kept in the rings, so modulation can go up without another prepare().
        static constexpr Real kMaxModDepthSamples = 32.0;

        static constexpr Real kMaxDiffuserMs = 60.0;
        static constexpr Real kMaxDiffusion = 0.9; // the allpasses' g

        static constexpr Real kDcBlockerR = 0.995;

        // Keeps a long tail out of the denormals. Its sign alternates: the DC blockers would take a constant out.
        static constexpr Real kDenormalGuard = 1.0e-20;

        // Samples between looks at the setters; a chunk is one more, as the countdown passes 0.
        static constexpr int kControlChunk = 16;

        // A Schroeder allpass, one stage of the diffuser: echoes with a flat spectrum.
        //   v[n] = x[n] − g·v[n−D],  y[n] = g·v[n] + v[n−D],  H(z) = (g + z^−D) / (1 + g·z^−D)
        class Allpass
        {
        public:
            void prepare (int maxDelaySamples);
            void reset() noexcept;

            void setDelaySamples (int d) noexcept
            {
                const int hi = size_ > 1 ? size_ - 1 : 1;
                delay_ = d < 1 ? 1 : (d > hi ? hi : d);
            }

            [[nodiscard]] int delaySamples() const noexcept { return delay_; }

            // The state v[n−d] inside the allpass, as of the last process().
            [[nodiscard]] Real tap (int d) const noexcept
            {
                return size_ > 0 ? buf_[static_cast<std::size_t> ((pos_ - 1 - d) & mask_)] : 0.0;
            }

            Real process (Real x, Real g) noexcept
            {
                if (size_ <= 0)
                    return x;

                const Real vD = buf_[static_cast<std::size_t> ((pos_ + size_ - delay_) & mask_)];
                const Real v = x - g * vD;
                buf_[static_cast<std::size_t> (pos_)] = v;
                pos_ = (pos_ + 1) & mask_;
                return g * v + vD;
            }

        private:
            std::vector<Real> buf_;
            int size_ = 0;
            int mask_ = 0;
            int pos_ = 0;
            int delay_ = 1;
        };

        // g = 10^(−3·D/RT60), D in seconds. rt60 <= 0 is FREEZE: exactly 1, nothing is lost.
        [[nodiscard]] static Real decayGainFor (Real delaySamples, Real rt60Seconds, Real fs) noexcept;

        // The unitary mix, in place.
        static void mixInPlace (Real* v, int numLines, Mixing m) noexcept
        {
            if (m == Mixing::Householder)
            {
                Real sum = 0.0;
                for (int i = 0; i < numLines; ++i)
                    sum += v[i];

                const Real k = 2.0 * sum / static_cast<Real> (numLines);
                for (int i = 0; i < numLines; ++i)
                    v[i] -= k;
                return;
            }

            if (numLines == 8) // HALL's 8 written out: the loop below, the same operations in the same order
            {
                Real a0 = v[0], a1 = v[1], a2 = v[2], a3 = v[3], a4 = v[4], a5 = v[5], a6 = v[6], a7 = v[7], t;
                t = a0; a0 = t + a1; a1 = t - a1;
                t = a2; a2 = t + a3; a3 = t - a3;
                t = a4; a4 = t + a5; a5 = t - a5;
                t = a6; a6 = t + a7; a7 = t - a7;
                t = a0; a0 = t + a2; a2 = t - a2;
                t = a1; a1 = t + a3; a3 = t - a3;
                t = a4; a4 = t + a6; a6 = t - a6;
                t = a5; a5 = t + a7; a7 = t - a7;
                t = a0; a0 = t + a4; a4 = t - a4;
                t = a1; a1 = t + a5; a5 = t - a5;
                t = a2; a2 = t + a6; a6 = t - a6;
                t = a3; a3 = t + a7; a7 = t - a7;
                const Real s8 = 0.35355339059327376220042218105242; // 1/sqrt(8)
                v[0] = a0 * s8; v[1] = a1 * s8; v[2] = a2 * s8; v[3] = a3 * s8;
                v[4] = a4 * s8; v[5] = a5 * s8; v[6] = a6 * s8; v[7] = a7 * s8;
                return;
            }

            // The butterfly, then 1/sqrt(M) to make it unitary, as literals to keep libm out.
            for (int len = 1; len < numLines; len <<= 1)
                for (int i = 0; i < numLines; i += (len << 1))
                    for (int j = 0; j < len; ++j)
                    {
                        const Real a = v[i + j];
                        const Real b = v[i + j + len];
                        v[i + j] = a + b;
                        v[i + j + len] = a - b;
                    }

            const Real s = numLines == 4    ? 0.5
                             : numLines == 16 ? 0.25
                                              : 0.35355339059327376220042218105242; // 1/sqrt(8)
            for (int i = 0; i < numLines; ++i)
                v[i] *= s;
        }

        // Allocates and clears. numLines becomes 4, 8 or 16 (Hadamard needs a power of two). Not from the interrupt.
        void prepare (Real sampleRate,
            int numLines,
            Mixing mixing,
            Real maxLineDelayMs = 200.0,
            Real maxPreDelayMs = 150.0);

        // Silences everything and starts the LFOs' phases again, so a render repeats bit for bit. Writes every line: see resetSome().
        void reset() noexcept;

        // reset() in parts, for the audio interrupt, which can't write every line at once. Each call silences up to maxSamples more;
        // the one that finishes does the rest of reset() and returns true.
        bool resetSome (int maxSamples) noexcept;

        // The setters only store: they take effect together at the next chunk.

        // A length becomes the nearest prime no other line has, so the lines' echoes don't line up.
        void setLineDelaySamples (int line, Real samples) noexcept;
        void setLineDelayMs (int line, Real ms) noexcept
        {
            setLineDelaySamples (line, ms * sampleRate_ * 0.001);
        }

        // The line delays set since move while the network sounds, one line at a time, its read faded from the old length to the new.
        // landLineDelays(): they jump.
        void glideLineDelays() noexcept
        {
            glide_ = canGlide_;
            dirty_ = true;
        }
        void landLineDelays() noexcept
        {
            glide_ = false;
            moving_ = -1;
            dirty_ = true;
        }

        // The lows' RT60 in seconds: damping shortens the top. <= 0 freezes the network (gain 1).
        void setRt60Seconds (Real seconds) noexcept
        {
            rt60_ = seconds;
            dirty_ = true;
        }

        // A one-pole LP in each line. <= 0, or near Nyquist: off, and not run at all.
        void setDampingHz (Real hz) noexcept
        {
            dampingHz_ = hz;
            dirty_ = true;
        }

        // 0 stages: a bit-exact bypass.
        void setDiffuserCount (int n) noexcept
        {
            diffuserCount_ = n < 0 ? 0 : (n > kMaxDiffusers ? kMaxDiffusers : n);
        }
        void setDiffuserDelayMs (int idx, Real ms) noexcept;
        void setDiffusion (Real g) noexcept
        {
            diffusion_ = g < 0.0 ? 0.0 : (g > kMaxDiffusion ? kMaxDiffusion : g);
        }

        // 0 is a bit-exact bypass.
        void setPreDelayMs (Real ms) noexcept
        {
            preDelayMs_ = ms;
            dirty_ = true;
        }

        // <= 0 is off, for either.
        void setInputLpHz (Real hz) noexcept
        {
            inLpHz_ = hz;
            dirty_ = true;
        }
        void setInputHpHz (Real hz) noexcept
        {
            inHpHz_ = hz;
            dirty_ = true;
        }

        // Depth 0 or rate 0: the LFOs stand still and the delays are fixed.
        void setModRateHz (Real hz) noexcept
        {
            modRateHz_ = hz;
            dirty_ = true;
        }
        void setModDepthSamples (Real samples) noexcept
        {
            modDepth_ = samples;
            dirty_ = true;
        }

        // On by default. Turn it off with a frozen network: its gain near Nyquist is over 1, and the held tail would grow.
        void setDcBlockEnabled (bool on) noexcept { dcBlockOn_ = on; }

        Stereo processSample (float x) noexcept
        {
            if (--chunkCountdown_ < 0)
            {
                chunkCountdown_ = kControlChunk;
                if (dirty_)
                    resolveControls();
                if (glide_)
                    glideChunk();
                if (modActive_) // hold the LFO's amplitude at 1: rounding makes it grow
                    for (int i = 0; i < numLines_; ++i)
                    {
                        const auto k = static_cast<std::size_t> (i);
                        const Real g = 1.5 - 0.5 * (lfoU_[k] * lfoU_[k] + lfoV_[k] * lfoV_[k]);
                        lfoU_[k] *= g;
                        lfoV_[k] *= g;
                    }
            }

            if (numLines_ <= 0)
                return {};

            Real in = static_cast<Real> (x);

            if (inHpActive_)
            {
                inHpState_ += inHpCoef_ * (in - inHpState_);
                in -= inHpState_;
            }
            if (inLpActive_)
            {
                inLpState_ += inLpCoef_ * (in - inLpState_);
                in = inLpState_;
            }

            in = preDelay (in);

            for (int k = 0; k < diffuserCount_; ++k)
                in = diffusers_[static_cast<std::size_t> (k)].process (in, diffusion_);

            Real v[kMaxLines]; // not zero-filled: lines past numLines_ are never read
            Real l = 0.0;
            Real r = 0.0;

            // Read once: each store into the arrays below would make the compiler read them again.
            const Real lfoCos = lfoCos_, lfoSin = lfoSin_, modDepth = modDepth_, maxLineDelay = readMax_, dampCoef = dampCoef_;
            for (int i = 0; i < numLines_; ++i)
            {
                Real d = lineDelay_[static_cast<std::size_t> (i)];
                if (modActive_)
                {
                    // A rotation: two MACs, no libm.
                    const Real u = lfoU_[static_cast<std::size_t> (i)];
                    const Real w = lfoV_[static_cast<std::size_t> (i)];
                    lfoU_[static_cast<std::size_t> (i)] = lfoCos * u - lfoSin * w;
                    lfoV_[static_cast<std::size_t> (i)] = lfoSin * u + lfoCos * w;
                    d += modDepth * w;
                    if (d < kMinLineDelaySamples)
                        d = kMinLineDelaySamples;
                    else if (d > maxLineDelay)
                        d = maxLineDelay;
                }

                const Real s = readLine (i, d);

                // The even lines are L, the odd ones R, alternating in sign: added up, both sides hold the one mode all the lines
                // share, which narrows the tail and repeats every line's length.
                if ((i & 1) == 0)
                    l = s - l;
                else
                    r = s - r;

                Real f = s;
                if (dampActive_)
                {
                    dampState_[static_cast<std::size_t> (i)] += dampCoef * (f - dampState_[static_cast<std::size_t> (i)]);
                    f = dampState_[static_cast<std::size_t> (i)];
                }
                if (dcBlockOn_)
                {
                    const Real o = f - dcPrev_[static_cast<std::size_t> (i)]
                                     + kDcBlockerR * dcState_[static_cast<std::size_t> (i)];
                    dcPrev_[static_cast<std::size_t> (i)] = f;
                    dcState_[static_cast<std::size_t> (i)] = o;
                    f = o;
                }
                v[static_cast<std::size_t> (i)] = f * decayGain_[static_cast<std::size_t> (i)];
            }

            mixInPlace (v, numLines_, mixing_);

            const Real inject = in * inputGain_ + denorm_;
            denorm_ = -denorm_;

            for (int i = 0; i < numLines_; ++i)
                lineBuf_[static_cast<std::size_t> (i) * static_cast<std::size_t> (lineStride_)
                         + static_cast<std::size_t> (writePos_)] = inject + v[i];

            writePos_ = (writePos_ + 1) & lineMask_;

            l *= tapGain_;
            r *= tapGain_;

            // Jot's tonal correction: a high shelf that gives back the average top the damping took. 1 at DC, and nothing with the damping off.
            if (tcActive_)
            {
                const Real ol = tcGain_ * (l - tcB_ * tcPrevL_);
                const Real orr = tcGain_ * (r - tcB_ * tcPrevR_);
                tcPrevL_ = l;
                tcPrevR_ = r;
                l = ol;
                r = orr;
            }

            return { static_cast<float> (l), static_cast<float> (r) };
        }

    private:
        // Linear. Call before writePos_ moves on: a delay >= 2 then reads written samples only.
        [[nodiscard]] Real readLine (int i, Real delaySamples) const noexcept
        {
            const Real rp = static_cast<Real> (writePos_) + static_cast<Real> (lineSize_) - delaySamples;
            const int idx = static_cast<int> (rp);
            const Real f = rp - static_cast<Real> (idx);
            const std::size_t base = static_cast<std::size_t> (i) * static_cast<std::size_t> (lineStride_);
            const Real a = lineBuf_[base + static_cast<std::size_t> (idx & lineMask_)];
            const Real b = lineBuf_[base + static_cast<std::size_t> ((idx + 1) & lineMask_)];
            return a + f * (b - a);
        }

        // Writes, then reads, so a delay of 0 gives back the sample just written.
        Real preDelay (Real x) noexcept
        {
            if (preSize_ <= 0)
                return x;

            preBuf_[static_cast<std::size_t> (prePos_)] = x;
            const Real rp = static_cast<Real> (prePos_) + static_cast<Real> (preSize_) - preDelaySamples_;
            const int idx = static_cast<int> (rp);
            const Real f = rp - static_cast<Real> (idx);
            const Real a = preBuf_[static_cast<std::size_t> (idx & preMask_)];
            const Real b = preBuf_[static_cast<std::size_t> ((idx + 1) & preMask_)];
            prePos_ = (prePos_ + 1) & preMask_;
            return a + f * (b - a);
        }

        void resolveControls() noexcept;

        Real sampleRate_ = 48000.0;
        int numLines_ = 0;
        Mixing mixing_ = Mixing::Hadamard;

        int lineSize_ = 0; // a line's ring, a power of two
        int lineStride_ = 0; // the distance between the lines in lineBuf_
        int lineMask_ = 0;
        int writePos_ = 0;
        Real maxLineDelay_ = 0.0;

        // A moving line is read from a stand-in, in the part of its own ring older than any line reaches: glideChunk() writes the two faded reads
        // there a chunk ahead, and lineDelay_ points there, so the per-sample loop runs as it is.
        static constexpr int kFade = 256; // samples a line's fade takes
        static constexpr int kSwing = 2 * static_cast<int> (kMaxModDepthSamples) + 4; // what a modulated read can reach over
        static constexpr int kStandIn = kSwing + 4; // its room at the old end of the ring
        std::array<Real, kMaxLines> target_ {}; // the lengths a glide is heading to
        std::array<Real, kMaxLines> gainTo_ {}; // and their loop gains, eased to
        Real readMax_ = 0.0; // the longest delay readLine may be asked for
        int moving_ = -1, next_ = 0, fadePos_ = 0, from_ = 0, to_ = 0;
        bool glide_ = false, canGlide_ = false;
        void glideChunk() noexcept;

        std::vector<Real> lineBuf_; // numLines_ × lineStride_
        std::array<Real, kMaxLines> requestedDelay_ {};
        std::array<Real, kMaxLines> lineDelay_ {};
        std::array<Real, kMaxLines> decayGain_ {};
        std::array<Real, kMaxLines> dampState_ {};
        std::array<Real, kMaxLines> dcState_ {};
        std::array<Real, kMaxLines> dcPrev_ {};
        std::array<Real, kMaxLines> lfoU_ {};
        std::array<Real, kMaxLines> lfoV_ {};

        std::array<Allpass, kMaxDiffusers> diffusers_ {};
        std::array<Real, kMaxDiffusers> diffuserMs_ {};
        int diffuserCount_ = 0;
        Real diffusion_ = 0.7;

        std::vector<Real> preBuf_;
        std::size_t clearPos_ = 0; // how far resetSome() has got
        void resetState() noexcept; // reset() after the buffers
        int preSize_ = 0;
        int preMask_ = 0;
        int prePos_ = 0;
        Real preDelaySamples_ = 0.0;
        Real preDelayMs_ = 0.0;
        Real maxPreDelaySamples_ = 0.0;

        // As set.
        Real rt60_ = 2.0;
        Real dampingHz_ = 0.0;
        Real inLpHz_ = 0.0;
        Real inHpHz_ = 0.0;
        Real modRateHz_ = 0.0;
        Real modDepth_ = 0.0;
        bool dcBlockOn_ = true;
        bool dirty_ = true;

        // Worked out from them.
        Real dampCoef_ = 0.0;
        bool dampActive_ = false;
        Real inLpCoef_ = 0.0;
        bool inLpActive_ = false;
        Real inHpCoef_ = 0.0;
        bool inHpActive_ = false;
        Real lfoCos_ = 1.0;
        Real lfoSin_ = 0.0;
        bool modActive_ = false;
        Real tcB_ = 0.0;
        Real tcGain_ = 1.0;
        bool tcActive_ = false;
        Real inputGain_ = 1.0; // 1/sqrt(M)
        Real tapGain_ = 1.0; // sqrt(2/M) × kTapLift

        Real inLpState_ = 0.0;
        Real inHpState_ = 0.0;
        Real tcPrevL_ = 0.0;
        Real tcPrevR_ = 0.0;
        Real denorm_ = kDenormalGuard;

        int chunkCountdown_ = 0;
    };
}
