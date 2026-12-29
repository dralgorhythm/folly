#pragma once
#include <stddef.h>
#include <stdint.h>

// How much of the samples' memory the strip (audio/Strip.h) may have, in frames: 20 seconds, or half, or a quarter, of
// what no lane needs. A short one must hold two bars, or looking back would say little: then it is 0.
namespace app {

inline uint32_t stripRoom(size_t free, uint32_t rate, uint32_t barFrames) {
    const uint32_t most = 20 * rate;
    for (uint32_t frames = most; frames >= most / 4; frames /= 2)
        if (frames <= free) return frames == most || frames / 2 >= barFrames ? frames : 0;
    return 0;
}

}   // namespace app
