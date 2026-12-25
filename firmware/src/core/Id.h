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
// The numbers of pictures that are no unit (a place of FINDS, an effect's scene) come from the same run of numbers and are in core/PictureId.h,
// which only the drawing code includes: a new id here or there is above every id in both (check_ids.py reads the two as one list).
// Whose a number is (docs/CHANGING.md, "Numbers"; tools/id_ranges.py): main's ids are 1..999, given out one by one. A build that is not main's
// (a fork, a branch that waits for its numbers) takes its ids from 20000..20999, any of them, so that no song of one build names another
// build's unit. Those need not rise, and a pull request to main is refused while it holds one. 1000..1999 and 21000..21999 are no unit's:
// they are the file numbers of the units' cast sheets (gfx/Cast.h).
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
constexpr UnitId LaneDelay = 35;   // fx/lane/Delay.cpp: an effect a lane holds (fx/lane/LaneFx.h), as the three below
constexpr UnitId LaneRoom = 36;
constexpr UnitId LaneChorus = 37;
constexpr UnitId LaneCrush = 38;
constexpr UnitId LaneAmp = 47;   // fx/lane/Amp.cpp: an effect a lane holds, as LaneDelay
constexpr UnitId LanePhaser = 48;
constexpr UnitId LaneStutter = 54;
constexpr UnitId LaneResonator = 55;
constexpr UnitId Owls = 57;   // world (#1485)
constexpr UnitId LaneBadLine = 58;   // fx/lane/BadLine.cpp (#1612)
constexpr UnitId LaneIce = 59;
constexpr UnitId Switchyard = 62;   // world (#1612); 60 and 61 are pictures
constexpr UnitId Bow = 63;   // engines/Bow.cpp (#1612); 64 is a picture
constexpr UnitId LaneLamp = 65;     // fx/lane/Lamp.cpp (#1612); 66 was never given, 68 and 70 are pictures
constexpr UnitId LaneCrease = 67;
constexpr UnitId LaneSinger = 71;   // fx/lane/Singer.cpp (#1612); 69 was never given
}  // namespace unit

// The engines whose value 0 is a sample of the library (app/SampleLib.h), so projects, kits and presets carry its lasting name: the sampler, and
// every registry row with kNeedsSamples (tests/app/test_grain_samples.cpp holds the two together: the model links no registry).
inline bool playsSample(UnitId engine) { return engine == unit::Sampler || engine == unit::Grain; }

}  // namespace core
