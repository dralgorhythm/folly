// World zero (world id 1): the transport, always on, free, never in a slot.
// Readings only (L6): BAR = position in the bar, BEAT = a ramp that falls from full at each beat,
// ENERGY = the host's Energy, fed in through knob 0. It proposes no hits, so it never changes a lane.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace transport {
constexpr uint8_t kEnergyKnob = 0;   // the host writes Energy 0..127 here; the player never sees it
extern const WorldDesc kDesc;
}   // namespace transport
}   // namespace worlds
