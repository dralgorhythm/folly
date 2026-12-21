#ifndef __AUDIO_CARD_BANKS_H
#define __AUDIO_CARD_BANKS_H

#include <stdint.h>

#include "app/Model.h"
#include "engines/Prism.h"

// The card banks (audio/WaveBanks.h) a project plays: each PRISM sound's BANK (-1: its built-in tables), once each. The main loop hands these,
// and the bank of a preset being previewed, to WaveBanks::want(); a slot holding one of them is never reused.
namespace audio {

constexpr int kCardBanksWanted = app::kSounds + 1;   // every sound's, and a preview's

inline int cardBanksOf(const app::Project& pj, int16_t ids[kCardBanksWanted]) {
    int n = 0;
    for (int p = 0; p < app::kSounds; ++p) {
        const app::Sound& s = pj.sounds[p];
        if (s.engine != core::unit::Prism) continue;
        const int16_t b = s.params[engines::prism::BANK];
        if (b < 0) continue;
        bool seen = false;
        for (int k = 0; k < n && !seen; ++k) seen = ids[k] == b;
        if (!seen) ids[n++] = b;
    }
    return n;
}

}  // namespace audio

#endif
