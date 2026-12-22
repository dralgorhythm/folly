// Every engine this build knows, by id (C3). Files store the id, never a position here; an unknown id loads as a silent placeholder (null)
// and saves back untouched. A new engine is an id line in core/Id.h, a row in Registry.cpp and its own .cpp. Same shape as worlds/Registry.h.
#pragma once
#include "engines/Engine.h"

namespace engines {
const EngineDesc* find(UnitId id);   // null for kNoUnit or an id this build lacks
int count();
const EngineDesc* at(int i);         // for listing and tests only; never stored
// The values of the engine's own preset `name` (its nParams of them), or null.
const int16_t* presetValues(const EngineDesc& d, const char* name);
// The registries as the model and the file see them (app::v10::ParamsOf): an engine's own table, COLOUR's, or CATHODE's (data here, its row
// the host's: audio/HostRows.h). Null for an id with no table (the model keeps such values as they are: the sampler until its table lands).
const ParamDef* paramsOf(UnitId id, int* count);
}  // namespace engines
