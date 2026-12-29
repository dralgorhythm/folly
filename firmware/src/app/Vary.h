#pragma once
// VARY: a lane's sound a little different, or a new one of its kind. Main loop only; packed.
#include <stdint.h>

#include "core/Id.h"

namespace app {

constexpr int kVaryFull = 20;
// Moves `params` (the engine's, in place) `amount` of kVaryFull of the way to the sound `seed` names, and returns how
// many moved. Each knob keeps its way as the amount grows. What tunes the sound, picks from a list, sets its level or
// is off stays.
int vary(core::UnitId engine, int16_t* params, int amount, uint32_t seed);

}   // namespace app
