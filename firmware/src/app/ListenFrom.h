#pragma once
// LISTEN's FROM knob (U05 #160, design L8): a column's source as one list a knob walks, and back. The stored form stays a kind plus indexes
// (app::Listen: never a position in a list that grows with the slots); this list is only how the page shows and turns it.
//
//   0              OFF
//   1 ..           world slot A's readings, then slot B's (cap::kWorldSlots x cap::kReadings)
//   then           world zero's readings: bar position, beat pulse, Energy (cap::kReadings)
//   then           hit velocity, hit value
// Appending a source kind appends to the end of the list; more slots or readings move the later entries, which is fine because only the
// stored form is saved.
#include "app/Model.h"
#include "core/Capacity.h"

namespace app {

constexpr int kListenWorldFrom = 1;
constexpr int kListenZeroFrom = kListenWorldFrom + cap::kWorldSlots * cap::kReadings;
constexpr int kListenVelFrom = kListenZeroFrom + cap::kReadings;
constexpr int kListenValueFrom = kListenVelFrom + 1;
constexpr int kListenFroms = kListenValueFrom + 1;   // entries on the FROM knob
static_assert(kListenSources == LSRC_VALUE + 1, "a new source kind gets its own place at the end of the FROM list");

inline int listenFrom(const Listen& c) {
    switch (c.source) {
        case LSRC_WORLD: return kListenWorldFrom + (c.slot % cap::kWorldSlots) * cap::kReadings + c.index % cap::kReadings;
        case LSRC_ZERO: return kListenZeroFrom + c.index % cap::kReadings;
        case LSRC_VEL: return kListenVelFrom;
        case LSRC_VALUE: return kListenValueFrom;
        default: return 0;
    }
}

// Sets the column's source from FROM entry `f` (clamped to the list); DEPTH and mode are kept. slot and index are 0 where the kind takes none.
inline void setListenFrom(Listen& c, int f) {
    f = f < 0 ? 0 : f >= kListenFroms ? kListenFroms - 1 : f;
    c.slot = c.index = 0;
    if (f == 0) c.source = LSRC_OFF;
    else if (f < kListenZeroFrom) { c.source = LSRC_WORLD; c.slot = (uint8_t)((f - kListenWorldFrom) / cap::kReadings); c.index = (uint8_t)((f - kListenWorldFrom) % cap::kReadings); }
    else if (f < kListenVelFrom) { c.source = LSRC_ZERO; c.index = (uint8_t)(f - kListenZeroFrom); }
    else if (f == kListenVelFrom) c.source = LSRC_VEL;
    else c.source = LSRC_VALUE;
}

}  // namespace app
