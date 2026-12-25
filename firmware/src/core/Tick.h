// C1 musical time. A Tick counts from PLAY in unswung musical time, cap::kTicksPerStep per step.
// The pinned artefact across targets is the hit list in ticks; sample positions are never pinned.
// core/TickClock.h is the one tick -> sample conversion, with swing and tempo anchors.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"

namespace core {

using Tick = uint32_t;   // 129 days at 240 BPM before it wraps

constexpr Tick kTicksPerBeat = cap::kStepsPerBeat * cap::kTicksPerStep;
constexpr Tick kTicksPerBar  = cap::kStepsPerBar * cap::kTicksPerStep;

constexpr Tick tickOf(uint32_t gstep, int sub) { return gstep * cap::kTicksPerStep + static_cast<uint32_t>(sub); }
constexpr uint32_t stepOf(Tick t) { return t / cap::kTicksPerStep; }
constexpr int subOf(Tick t) { return static_cast<int>(t % cap::kTicksPerStep); }

}  // namespace core
