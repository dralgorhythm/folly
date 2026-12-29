#include "worlds/Registry.h"

#include <string.h>

#include "core/Cold.h"
#include "core/Registry.h"
#include "worlds/Aftershock.h"
#include "worlds/Constellation.h"
#include "worlds/Fireflies.h"
#include "worlds/Loom.h"
#include "worlds/Owls.h"
#include "worlds/Pawnshop.h"
#include "worlds/Ringing.h"
#include "worlds/Sandpile.h"
#include "worlds/Switchyard.h"
#include "worlds/Tombola.h"
#include "worlds/Traffic.h"
#include "worlds/Transport.h"

namespace worlds {
namespace {
const WorldDesc* const kRows[] = {
    &transport::kDesc, &fireflies::kDesc,     &aftershock::kDesc, &sandpile::kDesc,
    &loom::kDesc,      &constellation::kDesc, &ringing::kDesc,    &tombola::kDesc,
    &traffic::kDesc,   &owls::kDesc,          &switchyard::kDesc,
#if DBOY_PAWNSHOP   // off until its page is built: firmware/CMakeLists.txt
    &pawnshop::kDesc,
#endif
};
constexpr int kRowCount = sizeof(kRows) / sizeof(kRows[0]);
}

static const WorldDesc* gLent = nullptr;
void lend(const WorldDesc* d) { gLent = d; }
const WorldDesc* find(UnitId id) {
    if (gLent && gLent->id == id) return gLent;
    if (core::isNone(id)) return nullptr;   // don't walk the rows
    for (const WorldDesc* d : kRows)
        if (d->id == id) return d;
    return nullptr;
}
int count() { return kRowCount; }
const WorldDesc* at(int i) { return i >= 0 && i < kRowCount ? kRows[i] : nullptr; }

int places() { return kRowCount - 1; }
const WorldDesc* atPlace(int place) {
    for (const WorldDesc* d : kRows)
        if (d->id != core::unit::Transport && --place == 0) return d;
    return nullptr;
}
int placeOf(UnitId id) {
    for (int p = 1; p <= places(); ++p)
        if (atPlace(p)->id == id) return p;
    return 0;
}
int presetOf(const WorldDesc& d, const uint8_t* knobs) {
    for (int i = 0; i < d.presets; ++i) {
        int same = 0;
        while (same < kKnobs && stopOf(d, d.preset[i].knobs, same).at == stopOf(d, knobs, same).at) ++same;
        if (same == kKnobs) return i;
    }
    return -1;
}

DBOY_COLD KnobStop stopOf(const WorldDesc& d, const uint8_t* knobs, int knob) {
    return d.stop ? d.stop(knobs, knob) : KnobStop{knobs[knob], knobs[knob]};
}
namespace {
KnobStop stopWith(const WorldDesc& d, const uint8_t* knobs, int knob, int value) {
    uint8_t k[kKnobs];
    memcpy(k, knobs, sizeof k);
    k[knob] = (uint8_t)value;
    return stopOf(d, k, knob);
}
constexpr int kTopValue = 127;
}
DBOY_COLD int lastStop(const WorldDesc& d, const uint8_t* knobs, int knob) {
    return stopWith(d, knobs, knob, kTopValue).at;
}
DBOY_COLD uint8_t valueAtStop(const WorldDesc& d, const uint8_t* knobs, int knob, int at) {
    const int last = lastStop(d, knobs, knob);
    at = at < 0 ? 0 : at > last ? last : at;
    int from = -1, to = -1;
    for (int v = 0; v <= kTopValue; ++v) {
        if (stopWith(d, knobs, knob, v).at != at) continue;
        if (from < 0) from = v;
        to = v;
    }
    return from < 0 ? knobs[knob] : (uint8_t)((from + to) / 2);
}

}   // namespace worlds
