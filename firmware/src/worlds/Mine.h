// The colour a World's scene marks the part the selected lane hears in (its CHANNEL): the lane's own, or cream while the lane is muted.
// Every scene shows that part, large enough to see CHANNEL turn; tests/app/test_units.cpp holds it.
#pragma once
#include "worlds/World.h"

namespace worlds {
inline uint32_t mineIn(const FaceIn& in) {
    constexpr uint32_t kCream = 0xf0e6cf;
    return in.channel < cap::kWorldChannels && in.part[in.channel] ? in.part[in.channel] : kCream;
}
}   // namespace worlds
