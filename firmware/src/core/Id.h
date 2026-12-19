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
constexpr UnitId Drum   = 12;  // engines/Drum.cpp (S10; 1..9 are S04 #190, 10..11 S08 #194)
constexpr UnitId Colour = 13;  // engines/Colour.cpp, the shared COLOUR stage (S10)
}  // namespace unit

}  // namespace core
