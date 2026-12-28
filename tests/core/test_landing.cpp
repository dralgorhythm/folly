// core/Landing.h: the grids a change lands on, and the queue the main loop posts it to.
#include "Check.h"
#include "core/Landing.h"

using namespace core;

static_assert(gridSteps(LandGrid::Step) == 1 && gridSteps(LandGrid::Beat) == cap::kStepsPerBeat &&
                  gridSteps(LandGrid::Bar) == cap::kStepsPerBar,
              "grids in steps");

int main() {
    bool step = true, beat = true, bar = true;
    for (uint32_t p = 0; p < (uint32_t)(cap::kGroundBars * cap::kStepsPerBar); ++p) {
        step = step && onGrid(p, LandGrid::Step);
        beat = beat && onGrid(p, LandGrid::Beat) == (p % cap::kStepsPerBeat == 0);
        bar = bar && onGrid(p, LandGrid::Bar) == (p % cap::kStepsPerBar == 0);
    }
    ok(step, "every step line is on the step grid (SHIFT: now)");
    ok(beat, "the beat grid is every kStepsPerBeat steps from the Ground's start");
    ok(bar, "the bar grid is every kStepsPerBar steps from the Ground's start");

    LandingRing r;
    Landing l{};
    ok(r.empty() && !r.pop(l), "a new queue is empty");
    int pushed = 0;
    for (int i = 0; i < cap::kLandings + 3; ++i)
        if (r.push(Landing{LandKind::MuteFlip, LandGrid::Bar, (uint8_t)i, 0, (uint16_t)(100 + i)})) ++pushed;
    ok(pushed == cap::kLandings, "a full queue refuses, nothing half-posted");
    bool order = true;
    for (int i = 0; i < cap::kLandings; ++i) order = order && r.pop(l) && l.a == i && l.v == 100 + i;
    ok(order && r.empty(), "taken in the order posted");
    for (int round = 0; round < 3 * cap::kLandings; ++round) {   // the indexes wrap
        r.push(Landing{LandKind::MuteFlip, LandGrid::Step, (uint8_t)round, 0, 0});
        order = order && r.pop(l) && l.a == (uint8_t)round;
    }
    ok(order && r.empty(), "the ring wraps");
    return done();
}
