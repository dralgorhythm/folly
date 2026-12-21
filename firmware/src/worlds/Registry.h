// Every world this build knows, by id. Files store the id, never a position here; an unknown id
// loads as a silent placeholder (null) and saves back untouched. A new world is a row and a file.
#pragma once
#include "worlds/World.h"

namespace worlds {
const WorldDesc* find(UnitId id);   // null for kNoUnit or an id this build lacks
int count();
const WorldDesc* at(int i);   // for listing and tests only; never stored
}
