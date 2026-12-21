// FILL's Energy ramp (app/Energy.h) on the host: feel test 4's rules, step by step. Pressed early or late it peaks on the last beat and drops
// on the bar line; held past the line it plateaus; let go early it is abandoned; SHIFT + FILL drains to Break by the line and comes back on one.
// Run: ctest --test-dir tests/build
#include <stdio.h>

#include <string>
#include <vector>

#include "app/Energy.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

constexpr int kBar = cap::kStepsPerBar;

// Levels for steps [0, n): `hold(step)` is what the key holds as that step's line sees it.
template <class Hold>
static std::vector<int> run(int n, uint8_t rest, Hold hold) {
    EnergyRamp r;
    std::vector<int> out;
    for (int s = 0; s < n; ++s) out.push_back(r.step((uint32_t)s, hold(s), rest));
    return out;
}
static std::string str(const std::vector<int>& v, int from, int to) {
    std::string s;
    for (int i = from; i < to; ++i) s += (char)('0' + v[i]);
    return s;
}

int main() {
    // Pressed on the bar's first step (16 to go), held to the line: Ground, Lift by halfway, Peak on the last beat, the drop on the line.
    {
        auto v = run(3 * kBar, EN_GROUND, [](int s) { return s >= kBar && s < 2 * kBar ? FH_FILL : FH_NONE; });
        ok(str(v, 0, kBar) == "1111111111111111", "no press, rest: " + str(v, 0, kBar));
        ok(str(v, kBar, 2 * kBar) == "1111112222223333", "a bar's fill: " + str(v, kBar, 2 * kBar));
        for (int s = kBar + 1; s < 2 * kBar; ++s) ok(v[s] >= v[s - 1], "the lift never falls back while held");
        ok(v[2 * kBar] == EN_GROUND, "the drop on the line");
    }
    // The drop is the bar line, whatever the hand does: let go one step late, Energy is already at rest on the line.
    {
        auto v = run(3 * kBar, EN_GROUND, [](int s) { return s >= 12 && s <= kBar ? FH_FILL : FH_NONE; });
        ok(str(v, 12, kBar + 2) == "333311", "pressed on the last beat: Peak at once, the line drops: " + str(v, 12, kBar + 2));
    }
    // Pressed one step before the line it jumps; still held one step after the line, it returns to Peak and plateaus across lines.
    {
        auto v = run(4 * kBar, EN_GROUND, [](int s) { return s >= kBar - 1 && s < 3 * kBar + 5 ? FH_FILL : FH_NONE; });
        ok(v[kBar - 1] == EN_PEAK && v[kBar] == EN_GROUND, "a late press jumps to Peak, and the line still drops");
        ok(str(v, kBar + 1, 3 * kBar + 5) == std::string(2 * kBar + 4, '3'), "held past the line: a plateau, bar lines included");
        // let go at 3 bars + 5: Peak to the next bar line, the drop on it
        ok(str(v, 3 * kBar + 5, 4 * kBar) == std::string(kBar - 5, '3'), "let go on the plateau: Peak to the bar line");
    }
    {
        auto v = run(5 * kBar, EN_GROUND, [](int s) { return s >= kBar - 1 && s < 3 * kBar + 5 ? FH_FILL : FH_NONE; });
        ok(v[4 * kBar] == EN_GROUND, "and the drop on it");
    }
    // Let go before the line: the fill is abandoned at the next step.
    {
        auto v = run(2 * kBar, EN_GROUND, [](int s) { return s >= 2 && s < 9 ? FH_FILL : FH_NONE; });
        ok(v[8] > EN_GROUND && v[9] == EN_GROUND && str(v, 9, 2 * kBar) == std::string(2 * kBar - 9, '1'), "let go early: back at rest at once");
    }
    // A tap shorter than a step: press and release land on the same line, so the line sees nothing held.
    {
        auto v = run(kBar, EN_GROUND, [](int) { return FH_NONE; });
        ok(str(v, 0, kBar) == std::string(kBar, '1'), "a tap with no step line under it does nothing");
    }
    // From Break the lift passes every level on its way; at Peak rest FILL changes nothing.
    {
        auto v = run(kBar, EN_BREAK, [](int) { return FH_FILL; });
        ok(str(v, 0, kBar) == "0000111122223333", "from Break: through every level to Peak on the last beat: " + str(v, 0, kBar));
        auto p = run(2 * kBar, EN_PEAK, [](int s) { return s < kBar + 3 ? FH_FILL : FH_NONE; });
        ok(str(p, 0, 2 * kBar) == std::string(2 * kBar, '3'), "resting at Peak: FILL changes nothing");
    }
    // SHIFT + FILL: drains to Break on the line, stays while held, comes back on the next line after the release.
    {
        auto v = run(4 * kBar, EN_LIFT, [](int s) { return s >= 4 && s < kBar + 6 ? FH_DRAIN : FH_NONE; });
        ok(v[3] == EN_LIFT && v[4] <= EN_LIFT && v[kBar - 1] >= EN_BREAK, "drain: from rest");
        for (int s = 5; s < kBar; ++s) ok(v[s] <= v[s - 1], "the drain never rises while held");
        ok(str(v, kBar, 2 * kBar) == std::string(kBar, '0'), "Break from the line, and after the release to the next line: " + str(v, kBar, 2 * kBar));
        ok(v[2 * kBar] == EN_LIFT, "back on the bar line after the release");
        auto a = run(kBar, EN_GROUND, [](int s) { return s >= 3 && s < 7 ? FH_DRAIN : FH_NONE; });
        ok(str(a, 0, kBar) == std::string(kBar, '1'), "a drain let go before the line, from Ground: nothing yet heard");
        auto b = run(kBar, EN_PEAK, [](int s) { return s >= 3 && s < 10 ? FH_DRAIN : FH_NONE; });
        ok(b[9] < EN_PEAK && b[10] == EN_PEAK, "a drain let go before the line: back at rest at once");
    }
    // Seams: lifted() is true exactly where the level is Peak by FILL; rising() and toLine() for a turnaround.
    {
        EnergyRamp r;
        for (int s = 0; s < kBar; ++s) {
            const int lv = r.step((uint32_t)s, FH_FILL, EN_GROUND);
            ok(r.lifted() == (lv == EN_PEAK), "lifted() at step " + std::to_string(s));
            ok(r.rising() && r.toLine() == kBar - s, "rising() and toLine() at step " + std::to_string(s));
        }
    }
    printf("energy: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
