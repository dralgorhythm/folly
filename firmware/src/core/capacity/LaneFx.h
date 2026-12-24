// The effects a lane holds (fx/lane/LaneFx.h).
// A capacity few files size themselves by has its own header here, so raising it rebuilds those files and not the firmware
// (core/Capacity.h has the ones a project's layout or the clock is made of, and the rule).
#pragma once

#ifndef DBOY_COMB   // COMB, CHORUS's third MODEL (#1612): a mover rides its NOTE
#define DBOY_COMB 0
#endif

namespace cap {

constexpr int kLaneFx         = 3;     // effects on one lane, in the order the player puts them
constexpr int kFxValues       = 10;    // values one of them has: WET, MODEL and the knobs of its page (int16 each)
constexpr int kFxPoints       = 4 + DBOY_COMB;     // values of an effect a mover can reach, besides WET
// Effects over all the lanes of a song, each with a line of its own from the moment it is chosen until it is taken out. The one after that is refused
// when it is chosen, and a file with more loses them as it loads: who has a line never depends on who played first. More than a block has time for.
constexpr int kLaneFxRunning  = 12;
constexpr int kFxStateBytes   = 496;   // what one remembers between blocks, beside its line
constexpr int kFxLineBytes    = 131072;   // its line in SDRAM, taken at start-up: 1.48 s of mono int16

}  // namespace cap
