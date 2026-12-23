// Stable ids for everything a file, a card, a script or a MIDI map can name (contract §0, "Registries").
// An id is append-only: never reused, never renumbered, never an array index. Files store the id, not a table position.
// A file that names an id this build lacks loads a silent placeholder and saves the id back untouched.
#pragma once
#include <stdint.h>

namespace core {

using UnitId = uint16_t;
constexpr UnitId kNoUnit = 0;   // "missing": silent, and kept as-is on save. Never a real unit's id.

// The one allocation home for unit ids, unique across every kind (engines, FX, worlds, cards, listen sources, ...).
// Append only: one `constexpr UnitId Name = N;` per line, N above every id before it. A unit that goes away keeps its
// line (mark it `// retired`) so its id is never handed out again. tests/core/check_ids.py holds this list to main's.
namespace unit {
constexpr UnitId Cathode = 1;      // the synth's sound pages (OSC1 .. MOD); the Cathode engine row keeps it after the cutover
constexpr UnitId SoundGlobal = 2;   // a sound's GLOBAL page (today a part's)
constexpr UnitId Sampler = 3;      // a sampler lane's pages; the sampler engine row keeps it after the cutover
constexpr UnitId FxDelay = 4;
constexpr UnitId FxReverb = 5;
constexpr UnitId FxChorus = 6;
constexpr UnitId FxComp = 7;
constexpr UnitId FxAmp = 8;
constexpr UnitId FxSend = 9;    // retired: DELAY and REVERB live in COLOUR (X04 #138), CHORUS is a send slot's since X10b (T25a)
constexpr UnitId Transport = 10;  // world zero (S08)
constexpr UnitId Fireflies = 11;  // world (S08)
constexpr UnitId Drum   = 12;  // engines/Drum.cpp (S10; 10..11 are S08 #194)
constexpr UnitId Colour = 13;  // engines/Colour.cpp, the shared COLOUR stage (S10)
constexpr UnitId Aftershock = 14; // world (S09)
constexpr UnitId Metal  = 15;  // engines/Metal.cpp (S11)
constexpr UnitId Sandpile = 16;   // world (W04)
constexpr UnitId Fm     = 17;  // engines/Fm.cpp (N03; 16 is Sandpile W04, 18 Modal N04)
constexpr UnitId Modal  = 18;  // engines/Modal.cpp (N04)
constexpr UnitId Ringing = 19;  // world (W03), the first of the ids held for the backdrop worlds
constexpr UnitId Loom   = 20;  // world (W06; 19, 21..23 held for Ringing, Constellation, Tombola, Traffic)
constexpr UnitId Constellation = 21;   // world (W05; 19, 22, 23 stay held for Ringing, Tombola, Traffic)
constexpr UnitId Tombola = 22;  // world (W07; 23 stays held for Traffic)
constexpr UnitId Traffic = 23;  // world (W08)
constexpr UnitId String = 24;  // engines/String.cpp (N05; 19..23 are held for the backdrop worlds)
constexpr UnitId Prism  = 25;  // engines/Prism.cpp (N-C1 #364), the macro oscillator that replaces CATHODE
constexpr UnitId FxPunch = 26; // fx/FxPunch.cpp, the PUNCH slot on the whole mix (X10b; design 12.1)
constexpr UnitId FxSlot = 27;  // the send slots' assignment (X10b: which shared effect slot A and B hold; app::FX_SLOTS)
constexpr UnitId Grain = 28;  // engines/Grain.cpp (N06 #155)
constexpr UnitId Movers = 29;  // the MOD page's place: a lane's four movers (W100)
constexpr UnitId FindsBeach = 30;   // no unit: the number of a picture (gfx/pages/Finds.cpp)
constexpr UnitId Evening = 31;  // no unit either: the shore of the knock (gfx/KnockFace.cpp)
constexpr UnitId FindsVillage = 32;   // as FindsBeach
constexpr UnitId FindsWoods = 33;
constexpr UnitId FindsLake = 34;
constexpr UnitId LaneDelay = 35;   // fx/lane/Delay.cpp: an effect a lane holds (fx/lane/LaneFx.h), as the three below
constexpr UnitId LaneRoom = 36;
constexpr UnitId LaneChorus = 37;
constexpr UnitId LaneCrush = 38;
constexpr UnitId Theatre = 39;  // the paper theatre, where effects are shown (gfx/scenes/Theatre.h)
constexpr UnitId Porch = 40;   // as Evening, its other side (gfx/KnockFace.cpp)
constexpr UnitId RiceHill = 41;   // CRUSH (gfx/scenes/EffectScenes.h)
constexpr UnitId Forge = 42;      // AMP
constexpr UnitId CiderPress = 43; // COMP, and its cast
constexpr UnitId SunField = 44;   // PUMP, and its cast
constexpr UnitId Fountains = 45;  // EQ
constexpr UnitId Lavender = 46;   // PHASER
constexpr UnitId LaneAmp = 47;   // fx/lane/Amp.cpp: an effect a lane holds, as LaneDelay
}  // namespace unit

// The engines whose value 0 is a sample of the library (app/SampleLib.h), so projects, kits and presets carry its lasting name: the sampler, and
// every registry row with kNeedsSamples (tests/app/test_grain_samples.cpp holds the two together: the model links no registry).
inline bool playsSample(UnitId engine) { return engine == unit::Sampler || engine == unit::Grain; }

}  // namespace core
