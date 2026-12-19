// C1 musical time (contract §1). A Tick counts from PLAY in unswung musical time, cap::kTicksPerStep per step.
// The pinned artefact across targets is the hit list in ticks; sample positions are never pinned.
// TickClock (the one tick -> sample conversion, with swing and tempo anchors) is drafted by S05 with the Sequencer.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"

namespace cap {
constexpr int kStepsPerBeat = 4;    // 4/4
constexpr int kStepsPerBar  = 16;
}  // namespace cap

namespace core {

using Tick = uint32_t;   // 129 days at 240 BPM before it wraps

constexpr Tick kTicksPerBeat = cap::kStepsPerBeat * cap::kTicksPerStep;
constexpr Tick kTicksPerBar  = cap::kStepsPerBar * cap::kTicksPerStep;

constexpr Tick tickOf(uint32_t gstep, int sub) { return gstep * cap::kTicksPerStep + static_cast<uint32_t>(sub); }
constexpr uint32_t stepOf(Tick t) { return t / cap::kTicksPerStep; }
constexpr int subOf(Tick t) { return static_cast<int>(t % cap::kTicksPerStep); }

}  // namespace core
