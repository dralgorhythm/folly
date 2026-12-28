// core/Tick.h: steps and sub-steps to ticks and back.
#include "Check.h"
#include "core/Tick.h"

using namespace core;

static_assert(tickOf(0, 0) == 0 && tickOf(1, 0) == cap::kTicksPerStep && tickOf(2, 5) == 2 * cap::kTicksPerStep + 5,
              "tickOf");

int main() {
    bool round = true;
    for (uint32_t s = 0; s < 1000; s += 37)
        for (int sub = 0; sub < cap::kTicksPerStep; ++sub) {
            Tick t = tickOf(s, sub);
            round = round && stepOf(t) == s && subOf(t) == sub;
        }
    ok(round, "stepOf/subOf invert tickOf");
    ok(tickOf(1, -1) == tickOf(0, cap::kTicksPerStep - 1), "a negative sub (print offset) lands in the step before");
    const uint32_t lastStep = UINT32_MAX / cap::kTicksPerStep;
    ok(stepOf(tickOf(lastStep, 0)) == lastStep, "no wrap until the last whole step");
    return done();
}
