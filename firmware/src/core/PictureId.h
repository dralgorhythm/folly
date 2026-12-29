// Numbers of pictures that belong to no unit. A picture's card file is named by its number (/FOLLY/BD/bdNNNNN.nbd), as
// a World's is by its unit id, so these share core/Id.h's numbers and rules: append only, never reused, a new one above
// every id here AND there (tests/core/check_ids.py). In a header of their own so that a new picture rebuilds only the
// drawing code.
#pragma once
#include "core/Id.h"

namespace core {
namespace unit {
constexpr UnitId FindsBeach = 30;   // gfx/pages/Finds.cpp, as the next three
constexpr UnitId Evening = 31;   // the shore of the knock (gfx/KnockFace.cpp)
constexpr UnitId FindsVillage = 32;
constexpr UnitId FindsWoods = 33;
constexpr UnitId FindsLake = 34;
constexpr UnitId Theatre = 39;   // where effects are shown (gfx/scenes/Theatre.h)
constexpr UnitId Porch = 40;   // Evening's other side
constexpr UnitId RiceHill = 41;   // retired
constexpr UnitId Forge = 42;   // AMP (gfx/scenes/EffectScenes.h, as the next ones)
constexpr UnitId CiderPress = 43;   // COMP
constexpr UnitId SunField = 44;   // PUMP
constexpr UnitId Fountains = 45;   // EQ
constexpr UnitId Lavender = 46;
constexpr UnitId Television = 52;   // CRUSH
constexpr UnitId Orchard = 53;   // STUTTER
constexpr UnitId Sill = 56;   // RESONATOR
constexpr UnitId Wharf = 60;   // BAD LINE
constexpr UnitId IceShip = 61;   // ICE
constexpr UnitId House = 64;   // STEP (gfx/pages/House.cpp)
constexpr UnitId LampRoom = 68;   // LAMP
constexpr UnitId FoldCliff = 70;   // CREASE
constexpr UnitId Chapel = 72;   // SINGER
constexpr UnitId OpenWater = 73;   // SCOPE (gfx/scenes/Scope.h)
constexpr UnitId Jetty = 74;   // HARMONY (gfx/pages/Info.cpp)
constexpr UnitId Pets = 75;   // a cast sheet, no picture (gfx/Pets.h)
constexpr UnitId Cables = 76;   // gfx/pages/Cables.cpp
constexpr UnitId EveningLake = 77;   // holds nothing yet (gfx/pages/EmptyPlace.cpp)
constexpr UnitId Wireless = 83;   // SHORTWAVE (gfx/scenes/EffectScenes.h)
constexpr UnitId HillTown = 88;   // VOICE TUNE
}   // namespace unit
}   // namespace core
