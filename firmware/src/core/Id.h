// Stable ids for everything a file, card, script or MIDI map can name. Files store the id, never a table position.
// Append-only: never reused or renumbered. An id this build lacks loads as a silent placeholder and is saved back
// untouched.
#pragma once
#include <stdint.h>

namespace core {

using UnitId = uint16_t;
constexpr UnitId kNoUnit = 0;   // missing: silent, and kept on save

// The one list of unit ids, unique across every kind (engines, effects, worlds, ...). `constexpr UnitId Name = N;`, N
// above every id here and in core/PictureId.h, which shares the numbers. A unit that goes away keeps its line, marked
// `// retired`. tests/core/check_ids.py holds this. main's ids are 1..999. A build that isn't main's takes
// 20000..20999, in any order, and can't merge while it holds one (docs/CHANGING.md, "Numbers"). 1000..1999 and
// 21000..21999 are the file numbers of the units' cast sheets (gfx/Cast.h).
namespace unit {
constexpr UnitId Cathode = 1;   // retired as an engine; its sound pages (OSC1 .. MOD)
constexpr UnitId SoundGlobal = 2;   // a sound's GLOBAL page
constexpr UnitId Sampler = 3;   // a sampler lane's pages
constexpr UnitId FxDelay = 4;
constexpr UnitId FxReverb = 5;
constexpr UnitId FxChorus = 6;
constexpr UnitId FxComp = 7;
constexpr UnitId FxAmp = 8;
constexpr UnitId FxSend = 9;   // retired
constexpr UnitId Transport = 10;   // world
constexpr UnitId Fireflies = 11;   // world
constexpr UnitId Drum = 12;   // engine
constexpr UnitId Colour = 13;   // engines/Colour.cpp
constexpr UnitId Aftershock = 14;   // world
constexpr UnitId Metal = 15;   // engine
constexpr UnitId Sandpile = 16;   // world
constexpr UnitId Fm = 17;   // engine
constexpr UnitId Modal = 18;   // engine
constexpr UnitId Ringing = 19;   // world
constexpr UnitId Loom = 20;   // world
constexpr UnitId Constellation = 21;   // world
constexpr UnitId Tombola = 22;   // world
constexpr UnitId Traffic = 23;   // world
constexpr UnitId String = 24;   // engine
constexpr UnitId Prism = 25;   // engine
constexpr UnitId FxPunch = 26;   // the slot on the whole mix
constexpr UnitId FxSlot = 27;   // which shared effect send slots A and B hold (app::FX_SLOTS)
constexpr UnitId Grain = 28;   // engine
constexpr UnitId Movers = 29;   // a lane's four movers
// an effect a lane holds (fx/lane/LaneFx.h), as every Lane... below
constexpr UnitId LaneDelay = 35;
constexpr UnitId LaneRoom = 36;
constexpr UnitId LaneChorus = 37;
constexpr UnitId LaneCrush = 38;
constexpr UnitId LaneAmp = 47;
constexpr UnitId LanePhaser = 48;
constexpr UnitId LaneStutter = 54;
constexpr UnitId LaneResonator = 55;
constexpr UnitId Owls = 57;   // world
constexpr UnitId LaneBadLine = 58;
constexpr UnitId LaneIce = 59;
constexpr UnitId Switchyard = 62;   // world
constexpr UnitId Bow = 63;   // engine
constexpr UnitId LaneLamp = 65;   // 66 and 69 were never given
constexpr UnitId LaneCrease = 67;
constexpr UnitId LaneSinger = 71;
constexpr UnitId Pawnshop = 79;   // world
constexpr UnitId LaneShortwave = 82;
constexpr UnitId Live = 84;   // engine
constexpr UnitId LaneVoiceTune = 87;
}   // namespace unit

// Engines whose value 0 is a library sample (app/SampleLib.h), which files store by its lasting name: every registry
// row with kNeedsSamples.
inline bool playsSample(UnitId engine) { return engine == unit::Sampler || engine == unit::Grain; }

}   // namespace core
