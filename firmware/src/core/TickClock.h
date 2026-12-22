// C1 rule 7: the one tick -> sample conversion (contract §1, TickClock). Owned by the Sequencer; swing is applied here
// and nowhere else. Its results are NOT pinned values: they are double maths, and the host builds with FMA while WASM
// has none. What is pinned is the hit list in ticks. Not for worlds: they never see samples (and this uses double).
//
// Tempo and swing are piecewise constant. An anchor says "step S starts at sample X; from there a step lasts L samples,
// and every odd step (by its number since PLAY) starts late by swing% of a step". So an even step is stretched to
// L * (1 + swing) and the odd one after it squeezed to L * (1 - swing), and a position inside a step is placed on that
// stretched or squeezed step: an arpeggio or a slice inside a swung step keeps its order and its share of the step.
// setTempoAt() moves the anchor to a step line; positions before it keep the previous anchor's map, so a note that
// started before a tempo change is placed as it was. A ramp over N bars is a run of anchors.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Tick.h"

namespace core {

// A position in musical time finer than a tick: 16.16 fixed point (a tick and a fraction), so a slice that falls
// between two ticks, or a gate in 32nds of a step, is held exactly enough to land on its sample.
using TickPos = uint64_t;
constexpr int kTickFracBits = 16;
constexpr TickPos kPosPerTick = TickPos(1) << kTickFracBits;
constexpr TickPos kPosPerStep = kPosPerTick * cap::kTicksPerStep;
constexpr TickPos posOf(Tick t) { return TickPos(t) << kTickFracBits; }
constexpr Tick tickAt(TickPos p) { return static_cast<Tick>(p >> kTickFracBits); }

class TickClock {
   public:
    // PLAY (or an outside clock's step): step `step` starts at `sample`, at `stepSamples` a step and `swingPct` 0..99.
    // Forgets every earlier anchor.
    void start(uint32_t step, double sample, double stepSamples, int swingPct) {
        cur_ = Seg{step, sample, stepSamples, swingPct / 100.0};
        prev_ = cur_;
    }
    // A new tempo or swing from step `step` on. Continuous: the step starts where the old map put it. The rule: call it
    // for the next step only. A landing at a future bar line calls it when that bar is the next step, never ahead, since
    // only one earlier map is kept. A step before the current anchor is clamped up to it.
    void setTempoAt(uint32_t step, double stepSamples, int swingPct) {
        if (step < cur_.step) step = cur_.step;
        const double at = start(cur_, step);
        if (step != cur_.step) prev_ = cur_;   // (a second edit before that step: it replaces the first, the map before stays)
        cur_ = Seg{step, at, stepSamples, swingPct / 100.0};
    }
    double sampleOf(TickPos p) const { return place(p >> kTickFracBits < TickPos(cur_.step) * cap::kTicksPerStep ? prev_ : cur_, p); }
    double sampleOfStep(uint32_t step) const { return sampleOf(TickPos(step) * kPosPerStep); }
    // Where step `step` would start with no swing: what a clock sent out goes by. An even step is on its line; an odd one a plain step after it.
    double sampleUnswung(uint32_t step) const {
        const uint32_t even = step & ~1u;
        return sampleOfStep(even) + (step & 1 ? (even < cur_.step ? prev_ : cur_).len : 0.0);
    }
    double stepSamples() const { return cur_.len; }
    int swingPct() const { return static_cast<int>(cur_.late * 100.0 + 0.5); }
    uint32_t anchorStep() const { return cur_.step; }

   private:
    struct Seg {
        uint32_t step;   // the anchor: this step starts at `sample`
        double sample, len, late;
    };
    // where step k (>= s.step) starts: the even steps between are stretched, the odd ones squeezed
    static double start(const Seg& s, uint32_t k) {
        // (32-bit throughout: a step number is under 2^32 / kTicksPerStep, so k + 1 cannot wrap, and the audio interrupt's M7 turns a
        // 64-bit count into a double through a library call)
        const uint32_t evens = (k + 1) / 2 - (s.step + 1) / 2;   // even step numbers in [s.step, k)
        const uint32_t odds = (k - s.step) - evens;
        return s.sample + double(evens) * s.len * (1.0 + s.late) + double(odds) * s.len * (1.0 - s.late);
    }
    static double place(const Seg& s, TickPos p) {
        // p / kPosPerStep and p % kPosPerStep without a 64-bit divide (a library call on the M7, twice per note placed): a position's
        // whole ticks are a Tick, 32 bits, and a step is kTicksPerStep of them. The same integers, so the same doubles
        const uint32_t tick = static_cast<uint32_t>(p >> kTickFracBits);
        const uint32_t k = tick / cap::kTicksPerStep;
        const uint32_t inStep = ((tick - k * cap::kTicksPerStep) << kTickFracBits) | (static_cast<uint32_t>(p) & (static_cast<uint32_t>(kPosPerTick) - 1));
        const double frac = double(inStep) / double(kPosPerStep);
        if (k < s.step) return s.sample - double(s.step - k) * s.len + frac * s.len;   // before the first anchor: unswung
        return start(s, k) + frac * s.len * (k % 2 ? 1.0 - s.late : 1.0 + s.late);
    }
    Seg cur_{0, 0.0, 1.0, 0.0}, prev_{0, 0.0, 1.0, 0.0};
};

}  // namespace core
