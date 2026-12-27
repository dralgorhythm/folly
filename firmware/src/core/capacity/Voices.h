// The voice pools, sized by what a block has time for. Read by the audio side only.
#pragma once

namespace cap {

constexpr int kVoices         = 24;    // shared by the lanes
constexpr int kSamplerVoices  = 16;    // shared by the samplers and the audition
constexpr int kStealFades     = 2;     // per pool: voices taken from another part that fade out (1.5 ms) instead of stopping dead
constexpr int kColourFades    = 2;     // lanes whose COLOUR fades to moved values at once (2.9 ms each); more than that step
constexpr int kAmpSlots       = 2;     // a part with its amp on takes one while it plays

}  // namespace cap
