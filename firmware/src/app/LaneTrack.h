// What a lane whose hits aren't steps (a world's, a followed lane's, a phrase's) just played, as HOME draws it. PRINT
// keeps the same pass (app/Print.h).
#pragma once
#include <stdint.h>
#include <string.h>

#include "app/HitRing.h"
#include "app/Model.h"
#include "app/Spelling.h"

namespace app {

struct LaneTrack {
    static constexpr int kPlaces = 64;   // a quarter step at 16 steps
    static constexpr uint8_t kBefore = 0x80;   // played in the pass before
    uint8_t at[kPlaces] = {};   // 0 nothing, else the loudest hit, 1..127, and kBefore
    int8_t note[kPlaces] = {};   // as the lane counts positions (app/Spelling.h)
};

inline bool playsByItself(const LaneHead& l) {
    return heardFrom(l) == SRC_WORLD || heardFrom(l) == SRC_FOLLOW || heardFrom(l) == SRC_PHRASE;
}

// Call under an AudioHold; reads back one pass. `steps`: the lane's own steps too. The ring has such a hit as the step
// stores it, so its position is read with the step's marks.
inline void trackOf(const HitRing& ring, const Project& pj, const Ground& g, int lane, bool steps, LaneTrack& out) {
    const LaneHead& l = g.lanes[lane];
    const int ground = (int)(&g - pj.grounds);
    const Follow grid = gridOf(lensOf(pj, l, lane));
    const uint8_t home = laneHome(l);
    const int n = l.len ? l.len : 1, now = ring.lastPos() % n;
    const int32_t last = ring.lastStep();
    if (last < 0) return;
    for (int k = ring.count(lane) - 1; k >= 0; --k) {
        const RingHit& h = ring.at(lane, k);
        const core::Tick t = ringTick(h);
        const int32_t back = last - (int32_t)(t / cap::kTicksPerStep);
        if (back > n) break;   // a world's hits are kept a little out of order
        if (back < 0 || back == n || ringGround(h) != ground) continue;   // decided ahead, or of another Ground
        if (!steps && ringStep(h) != kNoStep && heardFrom(l) != SRC_PHRASE) continue;   // its cell shows it
        const int step = back <= now ? now - back : now - back + n;
        const uint32_t x = (uint32_t)(step * cap::kTicksPerStep + (int)(t % cap::kTicksPerStep)) * LaneTrack::kPlaces /
            (uint32_t)(n * cap::kTicksPerStep);
        uint8_t& p = out.at[x];
        const uint8_t vel = ringVel(h) ? ringVel(h) : 1;
        if (vel > (p & 0x7f)) {
            p = (uint8_t)(vel | (back <= now ? 0 : LaneTrack::kBefore));
            out.note[x] = ringPosition(h) || ringStep(h) >= cap::kMaxSteps
                ? h.note
                : (int8_t)lens::notchOf(h.note, stepMarks(stepAt(g, lane, ringStep(h))), grid, home);
        }
    }
}

}   // namespace app
