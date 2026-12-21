#include "worlds/Registry.h"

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

}   // namespace worlds
