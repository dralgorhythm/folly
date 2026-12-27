// The numbers of pictures that belong to no unit: a place of FINDS, the shore of the knock, an effect's scene. A picture is found on the card by
// its number (/FOLLY/BD/bdNNNNN.nbd, tools/make_sd_content.py), as a World's scenery is by its unit id, so these come from the same run of
// numbers as core/Id.h's units and follow its rules: append only, never reused, a new one above every id here AND there
// (tests/core/check_ids.py reads the two files as one list). A picture of a build that is not main's takes its number from 20000..20999, as a unit
// does (core/Id.h says how).
// They have a header of their own because only the drawing code names them: a new picture then rebuilds the pages, not everything that
// knows what a unit is (on 2026-12-22 ten of eleven changes to core/Id.h were a picture, each rebuilding three quarters of the tests).
#pragma once
#include "core/Id.h"

namespace core {
namespace unit {
constexpr UnitId FindsBeach = 30;   // no unit: the number of a picture (gfx/pages/Finds.cpp)
constexpr UnitId Evening = 31;  // no unit either: the shore of the knock (gfx/KnockFace.cpp)
constexpr UnitId FindsVillage = 32;   // as FindsBeach
constexpr UnitId FindsWoods = 33;
constexpr UnitId FindsLake = 34;
constexpr UnitId Theatre = 39;  // the paper theatre, where effects are shown (gfx/scenes/Theatre.h)
constexpr UnitId Porch = 40;   // as Evening, its other side (gfx/KnockFace.cpp)
constexpr UnitId RiceHill = 41;   // the country of a place that holds nothing yet (gfx/pages/EmptyPlace.cpp)
constexpr UnitId Forge = 42;      // AMP (gfx/scenes/EffectScenes.h, as the next ones)
constexpr UnitId CiderPress = 43; // COMP, and its cast
constexpr UnitId SunField = 44;   // PUMP, and its cast
constexpr UnitId Fountains = 45;  // EQ
constexpr UnitId Lavender = 46;
constexpr UnitId Television = 52; // CRUSH, and its cast
constexpr UnitId Orchard = 53;    // STUTTER, and its cast
constexpr UnitId Sill = 56;       // RESONATOR, and its cast
constexpr UnitId Wharf = 60;      // BAD LINE, and its cast (staged, as IceShip)
constexpr UnitId IceShip = 61;    // ICE, and its cast
constexpr UnitId House = 64;      // STEP as a house (gfx/pages/House.cpp); 62 is a world, 63 an engine. Tiny is on the pets' sheet
constexpr UnitId LampRoom = 68;   // LAMP; 65 to 67 are the effects' own (staged)
constexpr UnitId FoldCliff = 70;  // CREASE (staged)
constexpr UnitId Chapel = 72;     // SINGER, and its cast (staged); 71 is the effect itself
constexpr UnitId OpenWater = 73;  // SCOPE, beside MIX (gfx/scenes/Scope.h)
constexpr UnitId Jetty = 74;      // HARMONY, and its cast (gfx/pages/Info.cpp)
constexpr UnitId Cables = 76;     // CABLES, the house and its wires (gfx/pages/Cables.cpp)
constexpr UnitId Pets = 75;       // Fern, Milo and Tiny in the Worlds: a cast sheet and no picture (gfx/Pets.h)
}  // namespace unit
}  // namespace core
