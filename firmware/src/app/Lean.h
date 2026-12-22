#ifndef __APP_LEAN_H
#define __APP_LEAN_H

#include "app/Cell.h"
#include "app/Model.h"
#include "app/Params.h"

// LEAN as the panel and the pictures show it (LaneHead::lean; the sequencer plays it: Sequencer.h).
namespace app {

// The earliest a lane can LEAN: a sampler loop in SYNC runs on the song's clock, its slices not known a step ahead, so it only leans late
inline int leanFloor(const Project& pj, const LaneHead& h, int lane) {
    const Sound& s = pj.sounds[lane];
    const bool loop = s.engine == core::unit::Sampler && (h.source == SRC_STEPS || h.source == SRC_EUCLID) &&
                      s.params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] == SLICE_SYNC;
    return loop ? 0 : lim::kLean.lo;
}
// How far the lane's hits sound off their lines, in ticks
inline int leanOf(const Project& pj, const LaneHead& h, int lane) {
    const int lo = leanFloor(pj, h, lane);
    return h.lean < lo ? lo : h.lean;
}

// A place off the grid, in ticks, as every knob that moves one says it: STEP's NUDGE, SOURCE's LEAN
inline void nudgeWords(Cell& c, int ticks) {
    if (!ticks) { c.value.add("ON GRID"); return; }
    c.value.sgn((ticks * 100 + (ticks > 0 ? 1 : -1) * cap::kTicksPerStep / 2) / cap::kTicksPerStep).ch('%');
    c.dest.add(ticks < 0 ? "EARLY" : "LATE");
}

}  // namespace app

#endif
