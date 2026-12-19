// C1: what every rhythm source emits (contract §1). 16 bytes. It carries no locks: it names (lane, step) and the resolver
// finds them. Sources: steps, euclid, worlds, follow, live keys. The render host splits the block at event offsets;
// an engine never sees one. A full queue drops the start with the highest rank number, never an end.
#pragma once
#include <stdint.h>

#include "core/Tick.h"

namespace core {

enum class Origin : uint8_t { Step, Euclid, WorldA, WorldB, Follow, Live };   // append-only: a value keeps its meaning

constexpr uint8_t kNoStep = 0xFF;   // NoteEvent::step for a hit no step owns (world, live key)
constexpr uint8_t kRanks  = 4;      // rank 0..kRanks-1 (design L4); 0 = most essential, Energy cuts the highest first

struct NoteEvent {
    Tick     tick;
    uint16_t gate;      // ticks; 0 = the engine decides (one-shot)
    uint8_t  lane;
    uint8_t  step;      // the step whose locks apply; kNoStep = none
    int8_t   note;
    uint8_t  vel;       // 1..127
    uint8_t  rank;      // 0..kRanks-1
    uint8_t  value;     // 0..127, the one per-hit value a LISTEN can route (design L4)
    Origin   origin;
    uint8_t  ratchet;   // count, from the step (design L2); 1 = plain
    uint8_t  pad[2];
};
static_assert(sizeof(NoteEvent) == 16, "C1: a note event is 16 bytes");

}  // namespace core
