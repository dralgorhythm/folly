#ifndef __AUDIO_NOTE_MOVE_H
#define __AUDIO_NOTE_MOVE_H

// What a sounding note keeps of its lane's movers (W100). A lane plays its newest hit's: this is an older note's own place in each wave that runs
// from its note, and how far that puts it from the lane. A note starts as a copy of the lane, so the notes struck together stay together, and
// cost no render call of their own until a later hit parts them.
#include <stdint.h>

#include "core/Capacity.h"
#include "core/capacity/Movers.h"

namespace audio {

struct NoteMove {
    static constexpr int kBend = cap::kListenPoints, kTargets = kBend + 1;   // the engine's points, then the bend in octaves
    static constexpr float kOne = 16383.0f;       // `apart` holds -2..2
    float at[cap::kMovers] = {};                  // the place in the cycle; or the value the note holds
    float age = 0.0f;                             // seconds, for the FADE
    uint16_t cycle[cap::kMovers] = {};
    int16_t apart[kTargets] = {};                 // what the note adds to the lane's
    uint8_t vel = 0, value = 0;
    bool together() const { for (int16_t a : apart) if (a) return false; return true; }
};

}  // namespace audio

#endif
