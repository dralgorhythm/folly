// Every world this build knows, by id. Files store the id, never a position here; an unknown id
// loads as a silent placeholder (null) and saves back untouched. A new world is a row and a file.
#pragma once
#include "worlds/World.h"

namespace worlds {
#if DBOY_RIDE
void lend(const WorldDesc* d);   // a test's own world, found by its id until it is taken back with null (no world rides yet: its tests bring one)
#endif
const WorldDesc* find(UnitId id);   // null for kNoUnit or an id this build lacks
int count();
const WorldDesc* at(int i);   // for listing and tests only; never stored

// The worlds a slot may hold, by place on a knob: 0 is none, then 1 .. places() in registry order. World zero (Transport) is not one of them:
// it is always on and proposes no hits (worlds/Transport.h).
int places();
const WorldDesc* atPlace(int place);   // null for 0
int placeOf(UnitId id);                // 0 for kNoUnit or an id this build lacks
int presetOf(const WorldDesc& d, const uint8_t* knobs);   // the preset these knob values play as, or -1. So two presets of one World never share every setting
KnobStop stopOf(const WorldDesc& d, const uint8_t* knobs, int knob);
int lastStop(const WorldDesc& d, const uint8_t* knobs, int knob);   // the last KnobStop::at the knob has while the others stand so. 0: it has one setting
uint8_t valueAtStop(const WorldDesc& d, const uint8_t* knobs, int knob, int at);   // the middle of the values that are stop `at` (clamped to those there are)
}
