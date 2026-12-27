// Every world this build knows, by id. Files store the id, never a position; an unknown id loads as a silent placeholder (null) and saves
// back untouched.
#pragma once
#include "worlds/World.h"

namespace worlds {
void lend(const WorldDesc* d);   // a test's own world, found by its id until taken back with null
const WorldDesc* find(UnitId id);   // null for kNoUnit or an unknown id
int count();
const WorldDesc* at(int i);   // for listing and tests; never store the position

// The worlds a slot may hold, by place on a knob: 0 is none, then 1 .. places(). Transport is not one: it is always on.
int places();
const WorldDesc* atPlace(int place);   // null for 0
int placeOf(UnitId id);                // 0 for kNoUnit or an unknown id
int presetOf(const WorldDesc& d, const uint8_t* knobs);   // the preset these knob values play as, or -1: so two presets of a world must differ
KnobStop stopOf(const WorldDesc& d, const uint8_t* knobs, int knob);
int lastStop(const WorldDesc& d, const uint8_t* knobs, int knob);   // the knob's last KnobStop::at with the others as they are; 0: it has one setting
uint8_t valueAtStop(const WorldDesc& d, const uint8_t* knobs, int knob, int at);   // the middle of the values that are stop `at` (clamped)
}
