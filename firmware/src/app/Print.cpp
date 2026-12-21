#include "app/Print.h"

#include <string.h>

namespace app {

static constexpr int kHalfStep = cap::kTicksPerStep / 2;   // a hit belongs to the nearest step: −12..+11 ticks round it (lim::kMicro)
static_assert(lim::kMicro.lo == -kHalfStep && lim::kMicro.hi == kHalfStep - 1, "the print offset is the step's timing offset (C1 §1.6)");

void planPrint(const HitRing& ring, int ground, int lane, int groundSteps, int gate, PrintPlan& out) {
    const int window = groundSteps > 0 ? groundSteps : 1;
    out.window = window;
    out.len = window < cap::kMaxSteps ? window : cap::kMaxSteps;
    out.hits = out.merged = out.cut = 0;
    for (int j = 0; j < cap::kMaxSteps; ++j) {
        freshStep(out.steps[j], gate);
        out.src[j] = kNoStep;
    }
    const int32_t end = ring.lastStep();   // the step just read, and its place in the Ground
    if (end < 0) return;
    const int endPos = ring.lastPos();
    for (int k = 0, n = ring.count(lane); k < n; ++k) {
        const RingHit& h = ring.at(lane, k);
        const core::Tick t = ringTick(h);
        const int32_t slot = (int32_t)((t + kHalfStep) / cap::kTicksPerStep);   // its nearest step since PLAY
        if (slot > end || slot <= end - window) continue;                        // outside the last pass (a hit queued ahead has not played)
        const int pos = ((endPos - (int)(end - slot)) % window + window) % window;   // its place in the Ground
        if (pos >= out.len) { ++out.cut; continue; }
        StepCore& s = out.steps[pos];
        if (stepOn(s)) { ++out.merged; continue; }
        s.flags = kStepOn;
        s.note = h.note;
        s.vel = h.vel;
        s.gate = h.gate;
        s.prob = 100;                                          // it played: chance is frozen
        s.micro = (int8_t)((int32_t)t - slot * cap::kTicksPerStep);
        s.energy = packEnergy(0, cap::kRanks - 1, 1);         // ... and so is the Energy that let it through
        s.cond = COND_ALWAYS;
        out.src[pos] = ringGround(h) == ground ? h.step : kNoStep;
        ++out.hits;
    }
}

// The old locks of lane step `src` (pool position `from`): where they start in the sorted snapshot, and how many.
static int locksOf(const StepLock* locks, int n, int from, int* first) {
    int lo = 0, hi = n;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (locks[mid].pos < from) lo = mid + 1;
        else hi = mid;
    }
    *first = lo;
    int k = lo;
    while (k < n && locks[k].pos == from) ++k;
    return k - lo;
}

int applyPrint(Ground& g, int lane, const PrintPlan& p, const StepLock* oldLocks, int nOldLocks) {
    memcpy(&g.steps[stepPos(lane, 0)], p.steps, sizeof(p.steps));
    LaneHead& h = g.lanes[lane];
    h.source = SRC_STEPS;   // frozen to steps
    h.len = (uint8_t)p.len;
    h.euK = h.euR = 0;
    int want = 0, first = 0;
    for (int j = 0; j < p.len; ++j)
        if (p.src[j] != kNoStep) want += locksOf(oldLocks, nOldLocks, stepPos(lane, p.src[j]), &first);
    int room = want;
    StepLock* out = &g.locks[openLaneLocks(g, lane, &room)];
    int put = 0;
    for (int j = 0; j < p.len && put < room; ++j) {   // in step order, each step's locks in key order: the pool stays sorted
        if (p.src[j] == kNoStep) continue;
        for (int k = 0, n = locksOf(oldLocks, nOldLocks, stepPos(lane, p.src[j]), &first); k < n && put < room; ++k) {
            out[put] = oldLocks[first + k];
            out[put++].pos = (uint16_t)stepPos(lane, j);
        }
    }
    markLocks(g, lane);
    return want - put;
}

}  // namespace app
