// C1: what every rhythm source emits. 16 bytes. It carries no locks: it names (lane, step) and the resolver
// finds them. Sources: steps, euclid, worlds, follow, live keys. The render host splits the block at event offsets;
// an engine never sees one. A full queue drops the start with the highest rank number, never an end.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Tick.h"

namespace core {

// Append-only: a value keeps its meaning. A world hit says which slot in NoteEvent::slot, so no slot count is baked in here.
enum class Origin : uint8_t { Step, Euclid, World, Follow, Live };

constexpr uint8_t kNoStep = 0xFF;   // NoteEvent::step for a hit no step owns (world, live key)

struct NoteEvent {
    Tick     tick;      // what a hit's dice go by. A step's is its tick; a hand's or a key's is a time, in no unit an engine may count in
    uint16_t gate;      // ticks; 0 = the engine decides (one-shot)
    uint8_t  lane;
    uint8_t  step;      // the step whose locks apply; kNoStep = none
    int8_t   note;
    uint8_t  vel;       // 1..127
    uint8_t  rank;      // 0..cap::kRanks-1 (design L4); 0 = most essential, Energy cuts the highest first
    uint8_t  value;     // 0..127, the one per-hit value a LISTEN can route (design L4)
    Origin   origin;
    uint8_t  ratchet;   // count, from the step (design L2); 1 = plain
    uint8_t  slot;      // the world slot for Origin::World, else 0
    int8_t   detune;    // cents, a per-hit pitch offset the engine latches in start() (design L22 DRIFT); 0 = none.
                        // Every engine that plays a pitch reads it (engines/Engine.h, start()).
};
static_assert(sizeof(NoteEvent) == 16, "C1: a note event is 16 bytes");

}  // namespace core
