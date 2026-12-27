// Whether something other than the project holds a sampler lane's loop away from the player's own points: the song or a take (app/SongKnobs.h), TEMP or
// its pedal. Such a loop is never searched (Ui::refreshLoops) and is given a join of its own (audio::Instrument). Either thread; the main loop with the audio held.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/Params.h"
#include "app/Temp.h"
#include "app/Transport.h"

namespace app {

// Is byte `off` of the project a value that moves lane `lane`'s loop: START, END, LOOP IN, the fade or a FINE?
inline bool movesLoop(uint32_t off, int lane) {
    constexpr uint32_t kSmp = 0, kLoop = 6 * kParamsPerPage;   // count-ok: the places of SMP and LOOP (kLanePageIds)
    static_assert(kLanePageIds[0] == PG_SMP && kLanePageIds[6] == PG_LOOP, "the sampler's pages in a sound's values");
    const uint32_t i = (off - (uint32_t)(offsetof(Project, sounds) + (size_t)lane * sizeof(Sound) + offsetof(Sound, params))) / 2;   // (one before the sound's wraps past them)
    return i == kSmp + 1 || i == kSmp + 2 || i == kLoop + LP_XFADE || i == kLoop + LP_UNIT || i == kLoop + LP_SFINE || i == kLoop + LP_EFINE || i == kLoop + LP_IN;
}
inline bool loopHeld(const Project& pj, const Transport& tp, int lane, bool temp) {   // `temp`: what TEMP holds counts too
    for (int i = 0; i < tp.knobs.n; ++i) if (movesLoop(tp.knobs.k[i].off, lane) && tp.knobs.k[i].last != tp.knobs.k[i].home) return true;
    if (!temp || !tempAway(tp.temp)) return false;
    for (int i = 0; i < tp.temp.n; ++i) if (movesLoop(tp.temp.e[i].off, lane) && tempGet(pj, tp.temp.e[i]) != tp.temp.e[i].home) return true;
    return false;
}

}  // namespace app
