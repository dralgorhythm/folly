// A parameter is named by the unit that owns it and an index inside that unit (contract §0, "Parameter ids").
// No reserved ranges. Locks, routes, presets, cards, MIDI maps and the web schema all use this.
#pragma once
#include <stdint.h>

#include "core/Id.h"

namespace core {

struct ParamId {
    UnitId  unit;
    uint8_t index;   // append-only inside its unit: a new parameter takes the next index, a removed one keeps its index retired
    uint8_t pad = 0; // explicit and zeroed: lock keys are compared and hashed as words
};
constexpr bool operator==(ParamId a, ParamId b) { return a.unit == b.unit && a.index == b.index; }
constexpr bool operator!=(ParamId a, ParamId b) { return !(a == b); }
static_assert(sizeof(ParamId) == 4, "a lock key fits a word");

}  // namespace core
