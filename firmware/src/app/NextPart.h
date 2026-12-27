// NEXT PART: from one good Ground, the next part of its song, written from its own lanes, chords and phrases. Which
// lane does what comes from its sound's role; what a part asks of a role is one table (kMoves, NextPart.cpp). The same
// Ground, part and number give the same Ground. What it leaves is ordinary steps and chords.
#pragma once
#include <stdint.h>

#include "app/Model.h"

namespace app {

enum class NextPart : uint8_t { Chorus, Breakdown, Drop, Bridge, Count };
constexpr int kNextParts = (int)NextPart::Count;
inline constexpr const char* kNextPartNames[] = {"CHORUS", "BREAKDOWN", "DROP", "BRIDGE"};   // in its order
static_assert(sizeof(kNextPartNames) / sizeof(kNextPartNames[0]) == (size_t)kNextParts, "a name per part");

// Writes part `part` of Ground `from` over Ground `to`. False, and nothing changes: `from` is `to` or plays nothing.
// `take`: which one, any number. Main loop only, and never on the Ground that plays.
bool makePart(Project& pj, int from, int to, NextPart part, uint32_t take);

}   // namespace app
