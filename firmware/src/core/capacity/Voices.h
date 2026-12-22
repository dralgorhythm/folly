// The voice pools and what a block shares out: sized by what a block has time for, read by the audio side only.
// A capacity few files size themselves by has its own header here, so raising it rebuilds those files and not the firmware
// (core/Capacity.h has the ones a project's layout or the clock is made of, and the rule).
#pragma once

namespace cap {

constexpr int kVoices         = 24;    // shared voice pool: as many as a block has time for
constexpr int kSamplerVoices  = 16;    // shared sampler voice pool (the samplers and the audition)
constexpr int kStealFades     = 2;     // per pool: voices taken from another part that fade out (1.5 ms) instead of stopping dead
constexpr int kColourFades    = 2;     // lanes whose COLOUR fades to moved values at once (2.9 ms each): a hand turns one; past these a card's lanes step
constexpr int kAmpSlots       = 2;     // amp inserts: a part with its amp on takes one while it plays (design: slots with defaults)

}  // namespace cap
