// NEXT PART: writes the next part of a song from one Ground's lanes, chords and phrases, as ordinary steps and chords.
// A lane's role decides what it does (kMoves, NextPart.cpp). The same Ground, part and `take` give the same result.
#pragma once
#include <stdint.h>

#include "app/Model.h"

namespace app {

enum class NextPart : uint8_t { Chorus, Breakdown, Drop, Bridge, Count };
constexpr int kNextParts = (int)NextPart::Count;
inline constexpr const char* kNextPartNames[] = {"CHORUS", "BREAKDOWN", "DROP", "BRIDGE"};   // in NextPart's order
static_assert(sizeof(kNextPartNames) / sizeof(kNextPartNames[0]) == (size_t)kNextParts, "a name per part");

// Writes over Ground `to`. False, and nothing changes: `from` is `to` or plays nothing. `take`: which variation, any
// number. Main loop only, and never on the Ground that plays.
bool makePart(Project& pj, int from, int to, NextPart part, uint32_t take);

}   // namespace app
