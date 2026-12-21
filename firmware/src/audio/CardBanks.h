#ifndef __AUDIO_CARD_BANKS_H
#define __AUDIO_CARD_BANKS_H

#include <stdint.h>

#include <initializer_list>

#include "app/Model.h"
#include "engines/Prism.h"

// The card banks (audio/WaveBanks.h) a project plays: each PRISM sound's BANK and O2 BANK (-1: no card bank), once each. The main loop hands
// these, and the banks of a preset being previewed, to WaveBanks::want(); a slot holding one of them is never reused.
namespace audio {

constexpr int kBanksPerSound = 2;                                     // BANK and O2 BANK
constexpr int kCardBanksWanted = (app::kSounds + 1) * kBanksPerSound;   // every sound's, and a preview's

// Adds one PRISM sound's banks to the n ids listed, each once; returns the new count.
inline int addCardBanks(const int16_t* params, int16_t* ids, int n) {
    for (const int16_t b : {params[engines::prism::BANK], params[engines::prism::O2_BANK]}) {
        bool seen = b < 0;
        for (int k = 0; k < n && !seen; ++k) seen = ids[k] == b;
        if (!seen) ids[n++] = b;
    }
    return n;
}

inline int cardBanksOf(const app::Project& pj, int16_t ids[kCardBanksWanted]) {
    int n = 0;
    for (int p = 0; p < app::kSounds; ++p)
        if (pj.sounds[p].engine == core::unit::Prism) n = addCardBanks(pj.sounds[p].params, ids, n);
    return n;
}

}  // namespace audio

#endif
