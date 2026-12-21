#include "audio/HostRows.h"

#include "engines/Registry.h"

namespace audio {
namespace {
const engines::EngineDesc* const kHostRows[] = {nullptr};   // none since CATHODE went (#368): every row is the kernel registry's
}  // namespace

const engines::EngineDesc* rowOf(core::UnitId id) {
    for (const engines::EngineDesc* d : kHostRows) if (d && d->id == id) return d;
    return engines::find(id);
}

uint32_t hostArenaBytes() {
    uint32_t most = 0;
    for (const engines::EngineDesc* d : kHostRows) if (d && d->arenaBytes > most) most = d->arenaBytes;
    for (int i = 0; i < engines::count(); ++i) if (engines::at(i)->arenaBytes > most) most = engines::at(i)->arenaBytes;
    return most;
}

}  // namespace audio
