#pragma once
// apart, so app/KitSwap.h need not see the row
#include "app/KitSwap.h"
#include "app/Row.h"
#include "core/Id.h"

namespace app {

// Loads the samples of the song's card kits; returns how many are missing. An export reads nothing midway
// (audio/SongExport.h), so its starter must call this first. `load(sample)`: is it there now?
template <typename Lib, typename Load>
inline int slotKitSamples(const Project& pj, const KitBank* bank, const Lib& lib, Load load) {
    int missing = 0;
    for (int i = 0; i < cap::kRowKits; ++i) {
        const Kit* k = rowKitUsed(pj, i) ? slotKitOnCard(pj, bank, (uint8_t)(kSlotKitNamed + i)) : nullptr;
        for (int l = 0; k && l < cap::kLanes; ++l) {
            const int s = k->sounds[l].params[0];
            if (core::playsSample(k->sounds[l].engine) && s >= 0 && s < lib.count && !lib.items[s].data && !load(s))
                ++missing;
        }
    }
    return missing;
}

}   // namespace app
