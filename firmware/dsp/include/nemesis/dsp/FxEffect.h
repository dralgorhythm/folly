#pragma once

#include <nemesis/dsp/Real.h>
#include <optional>
#include <string_view>

namespace nemesis::dsp
{
    // [T-FX-01 leaf B] What an INSTRUMENT FX instance's processor has to be
    // (ADR-038 D1/D6). One interface for all ten `tid`s; batch 1 implements CHORUS
    // and leaves the other nine DECLARED-AND-UNBUILT, which the chain represents as
    // a null processor and renders as a transparent pass-through — not silence, and
    // not a placeholder effect that colours the sound.
    //
    // THREAD CONTRACT, per method, because it is the whole risk on this path:
    //   * `prepare` — MESSAGE thread, may allocate. Called before the instance is
    //     published into a graph the audio thread can see.
    //   * `reset` — AUDIO thread. Flushes tails for the §DSP D6 hard-switch, so it
    //     must be alloc-free and noexcept. It is called on the first render after a
    //     reorder, never from the message thread, because the object may still be
    //     live in the outgoing graph until the swap is observed.
    //   * `process` — AUDIO thread, alloc-free. In place, stereo, `numSamples` frames.
    //   * `latencySamples` — read on both, so it must be a settled value after
    //     `prepare` and must not change per block; the chain's parallel-path
    //     alignment is computed once at publish time from it.
    class FxEffect
    {
    public:
        FxEffect() = default;
        virtual ~FxEffect() = default;

        FxEffect (const FxEffect&) = delete;
        FxEffect& operator= (const FxEffect&) = delete;
        FxEffect (FxEffect&&) = delete;
        FxEffect& operator= (FxEffect&&) = delete;

        virtual void prepare (Real sampleRate, int maxBlockSamples) = 0;
        virtual void reset() noexcept = 0;
        virtual void process (float* left, float* right, int numSamples) noexcept = 0;

        [[nodiscard]] virtual int latencySamples() const noexcept { return 0; }
    };
}
