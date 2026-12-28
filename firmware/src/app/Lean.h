#ifndef __APP_LEAN_H
#define __APP_LEAN_H

#include "app/Cell.h"
#include "app/Model.h"
#include "app/Params.h"

namespace app {

// A loop's slices are not known a step ahead, so it only leans late.
inline int leanFloor(const Project& pj, const LaneHead& h, int lane) {
    return loopRuns(pj, h, lane) ? 0 : lim::kLean.lo;
}
// In ticks.
inline int leanOf(const Project& pj, const LaneHead& h, int lane) {
    const int lo = leanFloor(pj, h, lane);
    return h.lean < lo ? lo : h.lean;
}

inline void nudgeWords(Cell& c, int ticks) {
    if (!ticks) {
        c.value.add("ON GRID");
        return;
    }
    c.value.sgn((ticks * 100 + (ticks > 0 ? 1 : -1) * cap::kTicksPerStep / 2) / cap::kTicksPerStep).ch('%');
    c.dest.add(ticks < 0 ? "EARLY" : "LATE");
}

}   // namespace app

#endif
