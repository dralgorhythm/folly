// The colour a scene marks the selected lane's CHANNEL in: the lane's own, or cream while the lane is muted. Every scene shows that part
// (tests/app/test_units.cpp holds it).
#pragma once
#include "worlds/World.h"

namespace worlds {
inline uint32_t mineIn(const FaceIn& in) {
    constexpr uint32_t kCream = 0xf0e6cf;
    return in.channel < cap::kWorldChannels && in.part[in.channel] ? in.part[in.channel] : kCream;
}
// Stopped: runs the state on, unheard, until all of it lies still. For a world whose tick only lets run out what has begun. It quickens, so
// four beats of motion fit in kRestTicks.
void settle(void* state, const FaceIn& in, const WorldDesc& d);
template <class State> State atRest(const FaceIn& in, const WorldDesc& d) {
    State s = *static_cast<const State*>(in.st);
    settle(&s, in, d);
    return s;
}
}   // namespace worlds
