// Whether the song, a take, TEMP or its pedal holds a sampler lane's loop away from the player's points: such a loop is
// never searched (Ui::refreshLoops) and gets a join of its own (audio::Instrument). Either thread; the main loop with
// the audio held.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/Params.h"
#include "app/Temp.h"
#include "app/Transport.h"

namespace app {

// `off`: a byte of the project
inline bool movesLoop(uint32_t off, int lane) {
    constexpr uint32_t kSmp = 0, kLoop = 6 * kParamsPerPage;
    static_assert(kLanePageIds[0] == PG_SMP && kLanePageIds[6] == PG_LOOP, "the sampler's pages in a sound's values");
    // an offset before the sound's wraps past them
    const uint32_t i =
        (off - (uint32_t)(offsetof(Project, sounds) + (size_t)lane * sizeof(Sound) + offsetof(Sound, params))) / 2;
    return i == kSmp + 1 || i == kSmp + 2 || i == kLoop + LP_XFADE || i == kLoop + LP_UNIT || i == kLoop + LP_SFINE ||
        i == kLoop + LP_EFINE || i == kLoop + LP_IN;
}
inline bool loopHeld(const Project& pj, const Transport& tp, int lane, bool temp) {
    for (int i = 0; i < tp.knobs.n; ++i)
        if (movesLoop(tp.knobs.k[i].off, lane) && tp.knobs.k[i].last != tp.knobs.k[i].home) return true;
    if (!temp || !tempAway(tp.temp)) return false;
    for (int i = 0; i < tp.temp.n; ++i)
        if (movesLoop(tp.temp.e[i].off, lane) && tempGet(pj, tp.temp.e[i]) != tp.temp.e[i].home) return true;
    return false;
}

}   // namespace app
