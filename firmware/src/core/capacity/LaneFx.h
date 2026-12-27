// The effects a lane holds (fx/lane/LaneFx.h).
#pragma once

namespace cap {

constexpr int kLaneFx         = 3;     // in the order the player puts them
constexpr int kFxValues       = 11;    // values an effect has: WET, MODEL and its page's knobs (int16 each)
constexpr int kFxPoints       = 5;     // values a mover can reach, besides WET
// Effects over all the lanes of a song. Each has a line from the moment it is chosen until it is taken out. One more is refused when chosen, or
// dropped as a file loads. More than a block has time for.
constexpr int kLaneFxRunning  = 12;
constexpr int kFxStateBytes   = 512;   // what one remembers between blocks, beside its line
constexpr int kFxLineBytes    = 131072;   // its line in SDRAM: 1.48 s of mono int16

}  // namespace cap
