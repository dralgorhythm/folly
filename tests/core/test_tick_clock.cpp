// core/TickClock.h: the one tick -> sample map. Swing stretches the even step and squeezes the odd one; a tempo change
// at a step line is continuous and leaves the positions before it where they were.
#include <math.h>

#include "Check.h"
#include "core/TickClock.h"

using namespace core;

static bool near(double a, double b) { return fabs(a - b) < 1e-6; }
static TickPos at(uint32_t step, double frac) { return TickPos(step) * kPosPerStep + TickPos(frac * double(kPosPerStep)); }

static_assert(kPosPerStep == kPosPerTick * cap::kTicksPerStep && tickAt(posOf(77)) == 77, "positions and ticks");

int main() {
    TickClock c;
    const double L = 5000.0;
    c.start(0, 1000.0, L, 0);
    ok(near(c.sampleOfStep(0), 1000.0) && near(c.sampleOfStep(8), 1000.0 + 8 * L) && near(c.sampleOf(at(3, 0.25)), 1000.0 + 3.25 * L),
       "no swing: a step is L samples and a position inside it is linear");

    c.start(0, 0.0, L, 20);
    ok(near(c.sampleOfStep(1), 1.2 * L) && near(c.sampleOfStep(2), 2 * L) && near(c.sampleOfStep(3), 3.2 * L),
       "swing 20: every odd step starts late by 20% of a step, the even ones stay on the grid");
    ok(near(c.sampleOf(at(0, 0.5)), 0.6 * L) && near(c.sampleOf(at(1, 0.5)), 1.2 * L + 0.4 * L),
       "inside a step: the even step is stretched, the odd one squeezed, so a sub-step keeps its share");
    bool order = true;
    double last = -1;
    for (TickPos p = 0; p < 8 * kPosPerStep; p += kPosPerTick) { const double s = c.sampleOf(p); order = order && s > last; last = s; }
    ok(order, "ticks stay in order through the swung steps");

    c.start(0, 0.0, L, 20);
    c.setTempoAt(3, L / 2, 20);   // twice the tempo from step 3 (odd: it starts late, as the old map put it)
    ok(near(c.sampleOfStep(3), 3.2 * L) && near(c.sampleOfStep(4), 3.2 * L + 0.4 * L) && near(c.sampleOfStep(5), 3.2 * L + 0.4 * L + 0.6 * L),
       "a tempo change at a step line is continuous; the steps after it are at the new length");
    ok(near(c.sampleOf(at(2, 0.5)), 2 * L + 0.6 * L), "a position before the change keeps the old map (a note that started before it)");
    c.setTempoAt(3, L / 4, 0);   // a second edit before step 3 plays: it replaces the first, the map before stays
    ok(near(c.sampleOfStep(3), 3.2 * L) && near(c.sampleOf(at(2, 0.5)), 2.6 * L) && near(c.sampleOfStep(4), 3.2 * L + L / 4),
       "a second edit at the same step replaces the first");
    ok(c.anchorStep() == 3 && near(c.stepSamples(), L / 4) && c.swingPct() == 0, "the anchor in force");

    c.start(0, 0.0, L, 0);
    c.setTempoAt(4, L, 0);
    c.setTempoAt(2, L / 2, 0);   // behind the anchor: clamped up to step 4, so nothing before it moves
    ok(c.anchorStep() == 4 && near(c.sampleOfStep(3), 3 * L) && near(c.sampleOfStep(5), 4 * L + L / 2), "a step behind the anchor is clamped up to it");

    c.start(100, 0.0, L, 10);
    ok(near(c.sampleOfStep(101), 1.1 * L) && near(c.sampleOfStep(100), 0.0), "swing goes by the step's number since PLAY, not since the anchor");
    c.start(101, 0.0, L, 10);
    ok(near(c.sampleOfStep(102), 0.9 * L), "an anchor on an odd step: that step is the squeezed one");
    return done();
}
