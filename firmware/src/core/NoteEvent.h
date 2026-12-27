// C1: what every rhythm source emits. It carries no locks: it names (lane, step) and the resolver finds them.
// The host splits the block at event offsets, so an engine never sees one. A full queue drops the start with the highest rank, never an end.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Tick.h"

namespace core {

// Append-only: a value keeps its meaning. Which world slot is in NoteEvent::slot.
enum class Origin : uint8_t { Step, Euclid, World, Follow, Live };

constexpr uint8_t kNoStep = 0xFF;   // a hit no step owns (world, live key)

struct NoteEvent {
    Tick     tick;      // what a hit's dice go by. A step's tick, or for a hand or a key a time in no unit an engine may count in
    uint16_t gate;      // ticks; 0 = one-shot: the engine decides
    uint8_t  lane;
    uint8_t  step;      // the step whose locks apply, or kNoStep
    int8_t   note;
    uint8_t  vel;       // 1..127
    uint8_t  rank;      // 0..cap::kRanks-1; 0 = most essential, Energy cuts the highest first
    uint8_t  value;     // 0..127, the per-hit value a LISTEN can route
    Origin   origin;
    uint8_t  ratchet;   // hits the step is split into; 1 = plain
    uint8_t  slot;      // the world slot for Origin::World, else 0; a field, so no count of slots is baked into Origin
    int8_t   detune;    // cents: DRIFT's pitch offset. Every pitched engine reads it in start()
};
static_assert(sizeof(NoteEvent) == 16, "C1: a note event is 16 bytes");

}  // namespace core
