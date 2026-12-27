#include <nemesis/dsp/Real.h>
#include "core/Cold.h"
#include <nemesis/dsp/ReverbCore.h>

#include <cmath>

namespace nemesis::dsp
{
    namespace
    {
        constexpr Real kTwoPi = 6.283185307179586476925286766559;

        // The tonal shelf's pole at most: 0.7 is a boost of 5.7× (15 dB) at Nyquist, however dark the damping.
        constexpr Real kMaxTonalCorrectionB = 0.7;

        // Multiples of the golden ratio spread any number of LFO phases about evenly round the circle.
        constexpr Real kPhaseSpread = 0.61803398874989484820458683436564;

        Real clampD (Real v, Real lo, Real hi) noexcept
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        Real onePoleHz (Real hz, Real fs) noexcept
        {
            return 1.0 - std::exp (-kTwoPi * clampD (hz, 1.0, 0.49 * fs) / fs);
        }

        bool isPrimeInt (int n) noexcept
        {
            if (n < 2)
                return false;
            if (n % 2 == 0)
                return n == 2;
            for (int f = 3; f * f <= n; f += 2)
                if (n % f == 0)
                    return false;
            return true;
        }

        // The prime nearest to `want` in [lo, hi] that no earlier line took: different primes share no factor, so no echoes line up.
        int pickDistinctPrime (Real want, const Real* taken, int takenCount, int lo, int hi) noexcept
        {
            if (hi < lo)
                return lo;

            const int centre = static_cast<int> (
                std::lround (clampD (want, static_cast<Real> (lo), static_cast<Real> (hi))));
            const int span = (hi - lo) + 1;

            for (int r = 0; r < span; ++r)
            {
                for (int sign = 0; sign < 2; ++sign)
                {
                    const int c = sign == 0 ? centre - r : centre + r;
                    if (c < lo || c > hi || !isPrimeInt (c))
                        continue;

                    bool used = false;
                    for (int k = 0; k < takenCount; ++k)
                        // Whole numbers, so == is safe.
                        if (taken[k] == static_cast<Real> (c))
                        {
                            used = true;
                            break;
                        }
                    if (!used)
                        return c;

                    if (r == 0)
                        break; // both signs are the same number
                }
            }
            return centre;
        }
    }

    void ReverbCore::Allpass::prepare (int maxDelaySamples)
    {
        int pow2 = 8;
        while (pow2 < maxDelaySamples + 2)
            pow2 <<= 1;

        size_ = pow2;
        mask_ = pow2 - 1;
        buf_.assign (static_cast<std::size_t> (size_), 0.0);
        pos_ = 0;
        if (delay_ > size_ - 1)
            delay_ = size_ - 1;
    }

    void ReverbCore::Allpass::reset() noexcept
    {
        for (Real& s : buf_)
            s = 0.0;
        pos_ = 0;
    }

    Real ReverbCore::decayGainFor (Real delaySamples, Real rt60Seconds, Real fs) noexcept
    {
        if (rt60Seconds <= 0.0 || fs <= 0.0)
            return 1.0;

        return std::pow (10.0, -3.0 * (delaySamples / fs) / rt60Seconds);
    }

    DBOY_COLD void ReverbCore::prepare (Real sampleRate,
        int numLines,
        Mixing mixing,
        Real maxLineDelayMs,
        Real maxPreDelayMs)
    {
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;

        numLines_ = numLines <= 4 ? 4 : (numLines <= 8 ? 8 : 16);
        mixing_ = mixing;

        // The longest delay, the modulation's depth and the read's neighbour, up to a power of two for masking.
        const Real wantLine = clampD (maxLineDelayMs, 1.0, 1.0e6) * sampleRate_ * 0.001;
        const Real need = wantLine + kMaxModDepthSamples + 2.0;

        int pow2 = 8;
        while (static_cast<Real> (pow2) < need)
            pow2 <<= 1;

        lineSize_ = pow2;
        lineMask_ = pow2 - 1;
        maxLineDelay_ = clampD (wantLine,
            kMinLineDelaySamples,
            static_cast<Real> (lineSize_) - kMaxModDepthSamples - 2.0);

        // Room at the old end of each ring for a stand-in, written a chunk ahead, past the longest read. Without it a glide is a jump.
        readMax_ = static_cast<Real> (lineSize_ - 2);
        canGlide_ = wantLine + kMaxModDepthSamples + 2.0 + kControlChunk + 1 < static_cast<Real> (lineSize_ - kStandIn);
        glide_ = false;
        moving_ = -1;

        lineStride_ = lineSize_ + 261; // so each line's write is in a D-cache set of its own
        lineBuf_.assign (static_cast<std::size_t> (numLines_) * static_cast<std::size_t> (lineStride_), 0.0);

        const Real wantPre = clampD (maxPreDelayMs, 0.0, 1.0e6) * sampleRate_ * 0.001;
        int prePow2 = 8;
        while (static_cast<Real> (prePow2) < wantPre + 2.0)
            prePow2 <<= 1;

        preSize_ = prePow2;
        preMask_ = prePow2 - 1;
        maxPreDelaySamples_ = clampD (wantPre, 0.0, static_cast<Real> (preSize_) - 2.0);
        preBuf_.assign (static_cast<std::size_t> (preSize_), 0.0);

        const int maxDiffSamples = static_cast<int> (kMaxDiffuserMs * sampleRate_ * 0.001) + 1;
        for (auto& ap : diffusers_)
            ap.prepare (maxDiffSamples);

        // Defaults a caller may set over: lines from 20 to 80 ms. All of one length would be a comb.
        for (int i = 0; i < kMaxLines; ++i)
        {
            const Real frac = numLines_ > 1 ? static_cast<Real> (i) / static_cast<Real> (numLines_ - 1) : 0.0;
            requestedDelay_[static_cast<std::size_t> (i)] = (20.0 + 60.0 * frac) * sampleRate_ * 0.001;
        }

        constexpr Real kDefaultDiffuserMs[kMaxDiffusers] = { 4.8, 7.3, 10.0, 12.7, 16.1, 19.3 };
        for (int i = 0; i < kMaxDiffusers; ++i)
            diffuserMs_[static_cast<std::size_t> (i)] = kDefaultDiffuserMs[i];

        // An impulse puts unit energy into the network, and each side's tap is level-neutral for uncorrelated lines.
        const Real m = static_cast<Real> (numLines_);
        inputGain_ = 1.0 / std::sqrt (m);
        constexpr Real kTapLift = 1.12; // the level the lines' shared mode added before the taps alternated in sign
        tapGain_ = std::sqrt (2.0 / m) * kTapLift;

        dirty_ = true;
        reset();
    }

    void ReverbCore::reset() noexcept
    {
        for (Real& s : lineBuf_)
            s = 0.0;
        for (Real& s : preBuf_)
            s = 0.0;
        clearPos_ = 0; // a whole reset() ends any resetSome() under way
        resetState();
    }

    bool ReverbCore::resetSome (int maxSamples) noexcept
    {
        const std::size_t nl = lineBuf_.size(), total = nl + preBuf_.size();
        std::size_t end = clearPos_ + static_cast<std::size_t> (maxSamples > 0 ? maxSamples : 0);
        if (end > total)
            end = total;
        for (std::size_t k = clearPos_; k < end; ++k)
            (k < nl ? lineBuf_[k] : preBuf_[k - nl]) = 0.0;
        clearPos_ = end;
        if (end < total)
            return false;
        clearPos_ = 0;
        resetState();
        return true;
    }

    void ReverbCore::resetState() noexcept
    {
        for (auto& ap : diffusers_)
            ap.reset();

        writePos_ = 0;
        prePos_ = 0;
        glide_ = false; // nothing left to fade
        moving_ = -1;

        for (int i = 0; i < kMaxLines; ++i)
        {
            dampState_[static_cast<std::size_t> (i)] = 0.0;
            dcState_[static_cast<std::size_t> (i)] = 0.0;
            dcPrev_[static_cast<std::size_t> (i)] = 0.0;

            const Real turns = static_cast<Real> (i) * kPhaseSpread;
            const Real phase = kTwoPi * (turns - std::floor (turns));
            lfoU_[static_cast<std::size_t> (i)] = std::cos (phase);
            lfoV_[static_cast<std::size_t> (i)] = std::sin (phase);
        }

        inLpState_ = 0.0;
        inHpState_ = 0.0;
        tcPrevL_ = 0.0;
        tcPrevR_ = 0.0;
        denorm_ = kDenormalGuard;

        dirty_ = true;
        chunkCountdown_ = 0; // the next sample resolves, so a setter called before it is in time
        resolveControls();
    }

    void ReverbCore::setLineDelaySamples (int line, Real samples) noexcept
    {
        if (line < 0 || line >= kMaxLines)
            return;

        requestedDelay_[static_cast<std::size_t> (line)] = samples;
        dirty_ = true;
    }

    void ReverbCore::setDiffuserDelayMs (int idx, Real ms) noexcept
    {
        if (idx < 0 || idx >= kMaxDiffusers)
            return;

        diffuserMs_[static_cast<std::size_t> (idx)] = ms;
        dirty_ = true;
    }

    void ReverbCore::resolveControls() noexcept
    {
        const int lo = static_cast<int> (kMinLineDelaySamples);
        const int hi = static_cast<int> (maxLineDelay_);

        auto& len = glide_ ? target_ : lineDelay_; // gliding, these are where the lines are going
        auto& gain = glide_ ? gainTo_ : decayGain_;
        for (int i = 0; i < numLines_; ++i)
        {
            const int p = pickDistinctPrime (requestedDelay_[static_cast<std::size_t> (i)],
                len.data(),
                i,
                lo,
                hi);
            len[static_cast<std::size_t> (i)] = static_cast<Real> (p);
            gain[static_cast<std::size_t> (i)] = decayGainFor (static_cast<Real> (p), rt60_, sampleRate_);
        }

        dampActive_ = dampingHz_ > 0.0 && dampingHz_ < 0.49 * sampleRate_;
        dampCoef_ = dampActive_ ? onePoleHz (dampingHz_, sampleRate_) : 1.0;

        // a is the damping filter's Nyquist-to-DC gain, (1−d)/(1+d); Jot's pole is b = (1−a)/(1+a).
        tcActive_ = false;
        tcB_ = 0.0;
        tcGain_ = 1.0;
        if (dampActive_)
        {
            const Real d = 1.0 - dampCoef_;
            const Real a = (1.0 - d) / (1.0 + d);
            const Real b = clampD ((1.0 - a) / (1.0 + a), 0.0, kMaxTonalCorrectionB);
            if (b > 0.0)
            {
                tcB_ = b;
                tcGain_ = 1.0 / (1.0 - b);
                tcActive_ = true;
            }
        }

        inLpActive_ = inLpHz_ > 0.0 && inLpHz_ < 0.49 * sampleRate_;
        inLpCoef_ = inLpActive_ ? onePoleHz (inLpHz_, sampleRate_) : 1.0;
        inHpActive_ = inHpHz_ > 0.0;
        inHpCoef_ = inHpActive_ ? onePoleHz (inHpHz_, sampleRate_) : 0.0;

        preDelaySamples_ = clampD (preDelayMs_ * sampleRate_ * 0.001, 0.0, maxPreDelaySamples_);

        // The phases are reset()'s: a new rate bends the sweep and doesn't start it again.
        modActive_ = modDepth_ > 0.0 && modRateHz_ > 0.0;
        modDepth_ = clampD (modDepth_, 0.0, kMaxModDepthSamples);
        if (modActive_)
        {
            const Real w = kTwoPi * clampD (modRateHz_, 0.0, 0.49 * sampleRate_) / sampleRate_;
            lfoCos_ = std::cos (w);
            lfoSin_ = std::sin (w);
        }
        else
        {
            lfoCos_ = 1.0;
            lfoSin_ = 0.0;
        }

        // Different primes here too.
        {
            std::array<Real, kMaxDiffusers> taken {};
            const int dLo = 1;
            const int dHi = static_cast<int> (kMaxDiffuserMs * sampleRate_ * 0.001);
            for (int i = 0; i < kMaxDiffusers; ++i)
            {
                const Real want = diffuserMs_[static_cast<std::size_t> (i)] * sampleRate_ * 0.001;
                const int p = pickDistinctPrime (want, taken.data(), i, dLo, dHi);
                taken[static_cast<std::size_t> (i)] = static_cast<Real> (p);
                diffusers_[static_cast<std::size_t> (i)].setDelaySamples (p);
            }
        }

        dirty_ = false;
    }

    // One chunk of a glide: ends the moving line's fade, starts the next line's, and writes the stand-in a chunk ahead.
    void ReverbCore::glideChunk() noexcept
    {
        constexpr int kAhead = kControlChunk + 1; // the samples from one chunk boundary to the next
        const int standIn = lineSize_ - kStandIn; // the stand-in's near end, samples back from the write head

        if (moving_ >= 0 && fadePos_ >= kFade + kSwing + 2) // (its swing reads back over the fade's end)
        {
            lineDelay_[static_cast<std::size_t> (moving_)] = static_cast<Real> (to_ + kSwing / 2);
            moving_ = -1;
        }
        for (int k = 0; k < numLines_ && moving_ < 0; ++k)
        {
            const int i = next_;
            next_ = next_ + 1 < numLines_ ? next_ + 1 : 0;
            const auto u = static_cast<std::size_t> (i);
            if (lineDelay_[u] == target_[u])
                continue;
            moving_ = i;
            fadePos_ = 0;
            from_ = static_cast<int> (lineDelay_[u]) - kSwing / 2; // the near end of the read's swing, before and after
            to_ = static_cast<int> (target_[u]) - kSwing / 2;
            lineDelay_[u] = static_cast<Real> (standIn + kSwing / 2);
            Real* const line = lineBuf_.data() + u * static_cast<std::size_t> (lineStride_);
            for (int d = 1; d < kSwing + 2; ++d) // what the stand-in would have held: the line as it was
                line[(writePos_ - standIn - d) & lineMask_] = line[(writePos_ - from_ - d) & lineMask_];
        }
        if (moving_ < 0) // every line is there
        {
            decayGain_ = gainTo_;
            glide_ = false;
            return;
        }
        for (int i = 0; i < numLines_; ++i)
        {
            const auto u = static_cast<std::size_t> (i);
            decayGain_[u] += 0.1 * (gainTo_[u] - decayGain_[u]);
        }
        Real* const line = lineBuf_.data() + static_cast<std::size_t> (moving_) * static_cast<std::size_t> (lineStride_);
        // one more than the chunk: a linear read takes its nearer neighbour too
        for (int s = 0; s <= kAhead; ++s)
        {
            const int pos = fadePos_ + s;
            const Real g = pos < kFade ? static_cast<Real> (pos) * (1.0 / kFade) : 1.0; // straight: it can never add energy to the loop
            const Real x = line[(writePos_ + s - from_) & lineMask_];
            line[(writePos_ + s - standIn) & lineMask_] = x + g * (line[(writePos_ + s - to_) & lineMask_] - x);
        }
        fadePos_ += kAhead;
    }
}
