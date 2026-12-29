#pragma once
#include <stdint.h>

#include "audio/Strip.h"

// A take made of what the strip still has. Main loop only.
namespace audio {

struct Kept {
    int16_t* at = nullptr;   // the sound, in one piece
    uint32_t line[Strip::Last::kMost + 1] = {};   // frames from there to each bar line, and to the end
    int bars = 0, firstBar = 0;   // 0 bars: the sound from line[0] to line[1]
};

// Copies `what` (Strip::last) to `to`, which has the room, while the strip goes on: the oldest first. What the strip
// wrote over meanwhile is left out, up to the next bar line. False: nothing is left. The strip must stay().
bool copyLast(const Strip& strip, const Strip::Last& what, int16_t* to, Kept& out);

// The same with no room beside it: the strip must be frozen, and is lost. Its ring is turned in place, and the sound
// moves down to `to`, which lies at or before the ring.
void takeRing(const Strip& strip, const Strip::Last& what, int16_t* ring, int16_t* to, Kept& out);

}   // namespace audio
