// A parameter's name everywhere (locks, routes, presets, cards, MIDI maps, the web schema): the unit that owns it and
// an index inside it.
#pragma once
#include <stdint.h>

#include "core/Id.h"

namespace core {

struct ParamId {
    UnitId unit;
    uint8_t index;   // append-only inside its unit; a removed one keeps its index
    uint8_t pad = 0;   // zeroed: lock keys are compared and hashed as words
};
constexpr bool operator==(ParamId a, ParamId b) { return a.unit == b.unit && a.index == b.index; }
constexpr bool operator!=(ParamId a, ParamId b) { return !(a == b); }
static_assert(sizeof(ParamId) == 4, "a lock key fits a word");

}   // namespace core
