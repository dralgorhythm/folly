// What a World that needs a lane hears in the tests that walk every World.
#pragma once
#include "worlds/WorldHost.h"

namespace worlds {

// A kick every two beats. A World that keeps names (C2 Input) hears two bars in eight, sounds of all three heights, and
// then nothing, so that it speaks for itself. Returns how many of `hit` it hears.
inline int heardAt(const WorldDesc& d, Slot& s, Tick t, WorldHit& hit) {
    if (d.ear != Ear::Needs) return 0;
    if (!d.names) {
        hit = {0, 110, 64, 0};
        return t % (2 * kTicksPerBeat) == 0;
    }
    constexpr Tick kTwo = 2 * kTicksPerBar, kPart = 3 * cap::kTicksPerStep;   // a tresillo's
    s.oldest = 1;
    const Tick in = t % (4 * kTwo);
    const int n = (int)(in / kPart);
    hit = {(uint8_t)(n % 3), (uint8_t)(70 + n * 13 % 57), (uint8_t)(1 + n), 0};
    return in < kTwo && in % kPart == 0;
}

}   // namespace worlds
