#pragma once
// VARY: a lane's sound a little different, or a new one of its kind. Main loop only; packed.
#include <stdint.h>

#include "core/Id.h"
#include "engines/Engine.h"

namespace app {

// Moves some of `params` (the engine's, in place) and returns how many. `page`: three of the knobs it shows, a little.
// Null: every knob that may move, further. What tunes the sound, picks from a list or sets its level stays.
int vary(core::UnitId engine, int16_t* params, const engines::PageDef* page, uint32_t seed);
// False: no knob of the page may move
bool canVary(core::UnitId engine, const engines::PageDef* page);

}   // namespace app
