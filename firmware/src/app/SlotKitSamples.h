#pragma once
// (a header of its own: only an export's start and its test ask, and app/KitSwap.h need not see the row for it)
#include "app/KitSwap.h"
#include "app/Row.h"
#include "core/Id.h"

namespace app {

// The samples of the card's kits a song's slots name that are not in memory: an export reads nothing midway (audio/SongExport.h), so whoever
// starts one of the song reads these first. `load(sample)` answers whether it is there now; returns how many are not.
template <typename Lib, typename Load>
inline int slotKitSamples(const Project& pj, const KitBank* bank, const Lib& lib, Load load) {
    int missing = 0;
    for (int i = 0; i < cap::kRowKits; ++i) {
        const Kit* k = rowKitUsed(pj, i) ? slotKitOnCard(pj, bank, (uint8_t)(kSlotKitNamed + i)) : nullptr;
        for (int l = 0; k && l < cap::kLanes; ++l) {
            const int s = k->sounds[l].params[0];
            if (core::playsSample(k->sounds[l].engine) && s >= 0 && s < lib.count && !lib.items[s].data && !load(s)) ++missing;
        }
    }
    return missing;
}

}  // namespace app
