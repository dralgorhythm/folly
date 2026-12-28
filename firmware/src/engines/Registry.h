// Every engine this build knows, by id. Files store the id, never a position here; an unknown id loads as a silent
// placeholder (null) and saves back untouched. A new engine is an id line in core/Id.h, a row in Registry.cpp and its
// own .cpp.
#pragma once
#include "engines/Engine.h"

namespace engines {
const EngineDesc* find(UnitId id);   // null for kNoUnit or an id this build lacks
int count();
const EngineDesc* at(int i);   // for listing and tests; never stored
// The values of the engine's own preset `name` (its nParams), or null.
const int16_t* presetValues(const EngineDesc& d, const char* name);
// An engine's own table, COLOUR's or a lane effect's. Null for an id with no table, the sampler's too: the model keeps
// such values as they are.
const ParamDef* paramsOf(UnitId id, int* count);
}   // namespace engines
