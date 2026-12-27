// C1 musical time. A Tick counts from PLAY, unswung, cap::kTicksPerStep per step. Targets agree on hits in ticks, never on sample positions.
// Only core/TickClock.h turns ticks into samples.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"

namespace core {

using Tick = uint32_t;   // wraps after 129 days at 240 BPM

constexpr Tick kTicksPerBeat = cap::kStepsPerBeat * cap::kTicksPerStep;
constexpr Tick kTicksPerBar  = cap::kStepsPerBar * cap::kTicksPerStep;

constexpr Tick tickOf(uint32_t gstep, int sub) { return gstep * cap::kTicksPerStep + static_cast<uint32_t>(sub); }
constexpr uint32_t stepOf(Tick t) { return t / cap::kTicksPerStep; }
constexpr int subOf(Tick t) { return static_cast<int>(t % cap::kTicksPerStep); }

}  // namespace core
