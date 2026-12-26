#include "app/Thin.h"

#include "core/Cold.h"

namespace app {

namespace {
struct Rank {   // where a hit stands among its lane's
    int mine, n = 0, less = 0, most = 0;
    void with(int s) { ++n; less += s < mine; most = s > most ? s : most; }
    bool rests(int share) const { return mine < most && less < thinHeld(share, n); }
};
bool heard(const Ground& g, int lane, int k) {
    const StepCore& s = stepAt(g, lane, k);
    return stepPlays(g, lane, k, false) && !belowWindow(s, g.rest) && !aboveWindow(s, g.rest);
}
int scoreAt(const Ground& g, int lane, int k) { return thinScore(stepAt(g, lane, k).vel, (uint32_t)k); }
}  // namespace

DBOY_COLD bool stepThinned(const Ground& g, int lane, int i) {
    const LaneHead& h = g.lanes[lane];
    if (!h.rests) return false;
    Rank r{scoreAt(g, lane, i)};
    for (int k = 0; k < h.len; ++k) if (heard(g, lane, k)) r.with(scoreAt(g, lane, k));
    return r.rests(h.rests);
}

DBOY_COLD int thinLeft(const Ground& g, int lane, int& n) {
    int left = 0;
    n = 0;
    for (int k = 0; k < g.lanes[lane].len; ++k) if (heard(g, lane, k)) { ++n; left += !stepThinned(g, lane, k); }
    return left;
}

DBOY_COLD bool ThinRing::rests(int lane, int share, int vel, uint32_t place, bool keep) {
    Rank r{thinScore(vel, place)};
    if (keep) score_[lane][at_[lane]++ % kKept] = (uint16_t)r.mine;
    if (!share) return false;
    for (const uint16_t s : score_[lane]) if (s) r.with(s);
    return r.rests(share);
}

}  // namespace app
