#include "worlds/Registry.h"

#include <string.h>

#include "core/Registry.h"
#include "worlds/Aftershock.h"
#include "worlds/Constellation.h"
#include "worlds/Fireflies.h"
#include "worlds/Loom.h"
#include "worlds/Ringing.h"
#include "worlds/Sandpile.h"
#include "worlds/Tombola.h"
#include "worlds/Traffic.h"
#include "worlds/Transport.h"

namespace worlds {
namespace {
const WorldDesc* const kRows[] = {&transport::kDesc, &fireflies::kDesc, &aftershock::kDesc, &sandpile::kDesc, &loom::kDesc, &constellation::kDesc, &ringing::kDesc, &tombola::kDesc, &traffic::kDesc};
constexpr int kRowCount = sizeof(kRows) / sizeof(kRows[0]);
}

const WorldDesc* find(UnitId id) {
    for (const WorldDesc* d : kRows)
        if (d->id == id && !core::isNone(id)) return d;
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
    for (int p = 1; p <= places(); ++p) if (atPlace(p)->id == id) return p;
    return 0;
}
int presetOf(const WorldDesc& d, const uint8_t* knobs) {
    for (int i = 0; i < d.presets; ++i) if (!memcmp(d.preset[i].knobs, knobs, kKnobs)) return i;
    return -1;
}

}   // namespace worlds
