// Every engine this build knows, by id (C3). Files store the id, never a position here; an unknown id loads as a silent placeholder (null)
// and saves back untouched. A new engine is an id line in core/Id.h, a row in Registry.cpp and its own .cpp. Same shape as worlds/Registry.h.
#pragma once
#include "engines/Engine.h"

namespace engines {
const EngineDesc* find(UnitId id);   // null for kNoUnit or an id this build lacks
int count();
const EngineDesc* at(int i);         // for listing and tests only; never stored
}  // namespace engines
