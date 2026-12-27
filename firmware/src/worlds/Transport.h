// World zero: the transport, always on, never in a slot, with readings and no hits: BAR = place in the bar, BEAT = a ramp that falls from
// full at each beat, ENERGY = the host's Energy.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace transport {
constexpr uint8_t kEnergyKnob = 0;   // the host writes Energy 0..127 here
extern const WorldDesc kDesc;
}   // namespace transport
}   // namespace worlds
