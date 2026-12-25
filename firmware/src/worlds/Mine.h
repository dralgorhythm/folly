// The colour a World's scene marks the part the selected lane hears in (its CHANNEL): the lane's own, or cream while the lane is muted.
// Every scene shows that part, large enough to see CHANNEL turn; tests/app/test_units.cpp holds it.
#pragma once
#include "worlds/World.h"

namespace worlds {
inline uint32_t mineIn(const FaceIn& in) {
    constexpr uint32_t kCream = 0xf0e6cf;
    return in.channel < cap::kWorldChannels && in.part[in.channel] ? in.part[in.channel] : kCream;
}
// Stopped: the state as it goes on by itself, unheard (no hit has room, so none lights anything), until all of it lies still. For a world whose
// tick only lets run out what has begun; `tick` 1 is on no line, so nothing turns. It starts at the song's pace and quickens, so the last slow
// creep is over by kRestTicks too: four beats of it (what a picture may spend) in one.
template <class State> State atRest(const FaceIn& in, const WorldDesc& d) {
    State s = *static_cast<const State*>(in.st);
    WorldIn w{};
    w.knobs = in.knobs;
    w.tick = 1;
    constexpr int kBeats = 4;
    const int rest = in.rest < kRestTicks ? in.rest : kRestTicks;
    for (int i = rest + (kBeats - 1) * rest * rest / kRestTicks; i > 0; --i) {
        WorldOut out{};
        d.tick(&s, w, out);
    }
    return s;
}
}   // namespace worlds
