// Host tests for firmware/src/cost/*: what things cost, the degrade ladder and the load governor.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

#include "cost/Degrade.h"
#include "audio/AheadLoad.h"
#include "cost/Governor.h"

using namespace cost;

static int gFail = 0, gChecks = 0;
#define CHECK(cond)                                                                                   \
    do {                                                                                              \
        ++gChecks;                                                                                    \
        if (!(cond)) { ++gFail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); }       \
    } while (0)
#define NEAR(a, b, tol) CHECK(std::fabs((double)(a) - (double)(b)) <= (tol))

static uint32_t rngState = 12345;
static uint32_t rnd() { rngState = rngState * 1664525u + 1013904223u; return rngState >> 8; }
static float rnd01() { return (rnd() & 0xFFFF) / 65535.0f; }

// A sound with `n` detail rungs, each saving some of its voice and some of its lane.
static PartDesc sound(int voices, int priority, int n) {
    PartDesc p;
    p.voices = (uint8_t)voices; p.priority = (uint8_t)priority; p.details = (uint8_t)n;
    p.voiceAt[0] = 1.0f + 0.3f * (float)n; p.laneAt[0] = 0.1f * (float)n;
    for (int k = 1; k <= n; ++k) { p.voiceAt[k] = p.voiceAt[k - 1] - 0.3f; p.laneAt[k] = p.laneAt[k - 1] - 0.1f; }
    return p;
}

static std::vector<PartDesc> randomParts(int n) {
    std::vector<PartDesc> v;
    for (int i = 0; i < n; ++i) {
        PartDesc p = sound(1 + rnd() % 5, rnd() % 3, rnd() % (kDetails + 1));
        p.sampler = rnd() % 4 == 0;
        p.amp = rnd() % 3 ? 0 : 1 + rnd() % 4;
        v.push_back(p);
    }
    return v;
}

static void testCosts() {
    CHECK(kPlainCycles > 0 && kVoiceBudget >= 15);                             // the board holds the 3 x 5 voices the panel allows
    // the budget is what the clock it ships with (520 MHz, firmware/CMakeLists.txt DBOY_CPU_520) leaves between idle and the governor's line
    const double units = (0.85 - 0.039) * 520e6 / 44100.0 / (kPlainCycles * 1.2);
    CHECK(kVoiceBudget - units < 0.5 && units - kVoiceBudget < 0.5);
    CHECK(kSamplerVoice > 0.0f && kCostReverb > 0.0f && kCostAmp[0] == 0.0f);
    CHECK(ampCost(0, true) == 0.0f && ampCost(2, true) < ampCost(1));          // LITE is cheaper than any whole model
    NEAR(partCost(sound(3, 0, 2)), 3.0f * 1.6f + 0.2f, 1e-5);                  // the voices, and the lane once
    PartDesc smp; smp.sampler = true; smp.voices = 4; NEAR(partCost(smp), 4.0f * kSamplerVoice, 1e-5);
    PartDesc bus; bus.fxBus = true; bus.fx = kFxDelay | kFxComp; NEAR(partCost(bus), kCostDelay + kCostComp, 1e-5);
}

static void testSignature() {   // everything the ladder is built from moves it
    const PartDesc a = sound(3, 1, 2);
    const uint32_t s = signature(a, kSignatureSeed);
    CHECK(signature(a, kSignatureSeed) == s);
    PartDesc b;
    b = a; b.voices = 4; CHECK(signature(b, kSignatureSeed) != s);
    b = a; b.priority = 2; CHECK(signature(b, kSignatureSeed) != s);
    b = a; b.sampler = true; CHECK(signature(b, kSignatureSeed) != s);
    b = a; b.amp = 1; CHECK(signature(b, kSignatureSeed) != s);
    b = a; b.voiceAt[1] += 0.01f; CHECK(signature(b, kSignatureSeed) != s);
    b = a; b.laneAt[2] += 0.01f; CHECK(signature(b, kSignatureSeed) != s);
}

static float totalCost(const PartDesc* p, int n) {
    float c = 0.0f;
    for (int i = 0; i < n; ++i) c += partCost(p[i]);
    return c;
}

static void testLadder() {
    for (int trial = 0; trial < 600; ++trial) {
        const auto parts = randomParts(1 + rnd() % 4);
        Step lad[kMaxSteps];
        const int n = static_cast<int>(parts.size());
        const int steps = buildLadder(parts.data(), n, lad, kMaxSteps);
        float cost = totalCost(parts.data(), n);
        for (int i = 0; i < steps; ++i) {
            CHECK(lad[i].saved() > 0.0f);                                         // every step buys something, and says how much
            std::vector<PartDesc> deg(parts);
            for (int p = 0; p < n; ++p) deg[p] = degraded(parts[p], p, lad, steps, i + 1);
            const float after = totalCost(deg.data(), n);
            NEAR(cost - after, lad[i].saved(), 1e-3);
            cost = after;
        }
        for (int p = 0; p < n; ++p) {                                             // walked to the end: one voice a part, and nothing left that saves anything
            const PartDesc all = degraded(parts[p], p, lad, steps, steps);
            CHECK(all.voices == 1 && all.amp == 0);
            for (int a = 1; a < static_cast<int>(Action::Count); ++a) {
                PartDesc t = all;
                if (apply(t, static_cast<Action>(a))) CHECK(partCost(all) - partCost(t) <= 0.001f);
            }
            NEAR(partCost(degraded(parts[p], p, lad, steps, 0)), partCost(parts[p]), 1e-6);
        }
    }
}

static void testLadderOrder() {
    Step lad[kMaxSteps];
    const PartDesc parts[3] = {sound(3, 2, 2), sound(3, 0, 2), sound(3, 1, 2)};   // not in priority order: index 1 is the lowest
    const int n = buildLadder(parts, 3, lad, kMaxSteps);
    CHECK(n == 3 * 2 + 3 * 2);
    const int want[] = {1, 1, 2, 2, 0, 0};                                      // the detail part by part, lowest priority first
    for (int i = 0; i < 6; ++i) CHECK(lad[i].action == Action::Detail && lad[i].part == want[i]);
    for (int i = 6; i < n; ++i) CHECK(lad[i].action == Action::StealVoice && lad[i].part == want[i - 6]);   // voices last, in the same order

    const PartDesc tie[2] = {sound(2, 1, 1), sound(2, 1, 1)};
    CHECK(buildLadder(tie, 2, lad, kMaxSteps) > 0 && lad[0].part == 1);         // equal priority: the later part degrades first

    PartDesc smp; smp.sampler = true; smp.voices = 4;
    const PartDesc two[2] = {smp, sound(2, 5, 1)};
    const int sn = buildLadder(two, 2, lad, kMaxSteps);
    CHECK(sn == 1 + 3 + 1 && lad[0].part == 1 && lad[0].action == Action::Detail);   // the synth's detail before anyone's voices,
    for (int i = 1; i < sn; ++i) CHECK(lad[i].action == Action::StealVoice && lad[i].part == (i < 4 ? 0 : 1));   // then the sampler's, which has only those

    // the shed order is the table: the sound's detail, amp quality, the amp, the sends, voices; the delay and the compressor are never shed
    PartDesc amp = sound(2, 0, 1); amp.amp = 3;
    PartDesc bus; bus.fxBus = true; bus.voices = 0; bus.priority = 9; bus.fx = static_cast<uint8_t>(kFxDelay | kFxReverb | kFxChorus | kFxComp);
    const PartDesc rows[2] = {amp, bus};
    const Action order[] = {Action::Detail, Action::AmpLite, Action::AmpOff, Action::ReverbOff, Action::ChorusOff, Action::StealVoice};
    CHECK(buildLadder(rows, 2, lad, kMaxSteps) == 6);
    for (int i = 0; i < 6; ++i) CHECK(lad[i].action == order[i]);

    const PartDesc one = sound(1, 0, 0);
    CHECK(buildLadder(&one, 1, lad, kMaxSteps) == 0);                          // nothing to give up: an empty ladder
}

static float simulate(Governor& g, const std::vector<float>& costAtLevel, float unitLoad, int blocks, int& changes, float noise = 0.03f) {
    int last = g.level(); changes = 0; float load = 0;
    for (int i = 0; i < blocks; ++i) {
        const int lv = g.level();
        load = costAtLevel[std::min(lv, static_cast<int>(costAtLevel.size()) - 1)] * unitLoad * (1.0f + noise * (rnd01() * 2 - 1));
        g.update(load, static_cast<int>(costAtLevel.size()) - 1);
        if (g.level() != last) { ++changes; last = g.level(); }
    }
    return load;
}

static void testGovernor() {
    // a plant whose cost falls as the ladder is climbed: 8.0 units, each step saves a bit
    std::vector<float> cost = {8.0f, 7.5f, 7.0f, 6.5f, 6.0f, 5.5f, 5.0f, 4.5f, 4.0f, 3.5f, 3.0f};
    {
        Governor g; int ch = 0;
        simulate(g, cost, 0.14f, 20000, ch);                                    // 8.0 x 0.14 = 1.12: far over the limit
        CHECK(g.level() > 0);
        CHECK(cost[g.level()] * 0.14f * 1.03f <= 0.97f);                         // settles where even a +3% block does not panic
        int ch2 = 0; simulate(g, cost, 0.14f, 20000, ch2);
        CHECK(ch2 == 0);                                                         // and then it STAYS there: no flapping
        // the load drops (notes released): it climbs back down to level 0, slowly
        std::vector<float> light = {2.0f, 1.9f, 1.8f};
        int ch3 = 0; Governor g2; g2.update(1.0f, 10);
        for (int i = 0; i < 10; ++i) g.update(0.9f, 10);
        simulate(g, light, 0.14f, 60000, ch3);
        CHECK(g.level() == 0);
    }
    {   // a panic climbs as many rungs as its caller reckons the overshoot needs, never past the ladder; without a figure, one
        Governor g;
        CHECK(g.update(1.2f, 10, 0.0f, 4) == 4);
        for (int b = 0; b < GovernorConfig().panicHoldBlocks; ++b) CHECK(g.update(1.2f, 10, 0.0f, 9) == 4);   // held: the new level must show first
        CHECK(g.update(1.2f, 10, 0.0f, 9) == 10);
        g.reset();
        CHECK(g.update(1.2f, 10) == 1);                                          // no figure: one
        g.reset();
        CHECK(g.update(9.0f, 200, 0.0f, 200) == GovernorConfig().panicMost);   // one outlier block is bounded
    }
    {
        Governor g;                                                              // one panic block climbs one step at once
        for (int i = 0; i < 100; ++i) g.update(0.4f, 5);
        CHECK(g.level() == 0);
        g.update(1.2f, 5); CHECK(g.level() == 1);
        const int hold = GovernorConfig().panicHoldBlocks;
        for (int i = 0; i < hold; ++i) g.update(1.2f, 5);                        // not again until the new level can show in the load
        CHECK(g.level() == 1);
        g.update(1.2f, 5); CHECK(g.level() == 2);                                 // still overrunning: the next step, inside the settle window
    }
    {
        Governor g;                                                              // after a DESCEND an overrun climbs back at once
        for (int i = 0; i < 200; ++i) g.update(1.2f, 5);
        const int lv = g.level(); CHECK(lv > 0);
        int i = 0;
        while (g.level() == lv && i++ < 100000) g.update(0.2f, 5);
        CHECK(g.level() == lv - 1);
        g.update(1.2f, 5); CHECK(g.level() == lv);
    }
    {
        Governor g;                                                              // sustained 0.9 climbs after enterBlocks; 0.8 never does
        for (int i = 0; i < 5000; ++i) g.update(0.8f, 5);
        CHECK(g.level() == 0);
        for (int i = 0; i < 5000; ++i) g.update(0.9f, 5);
        CHECK(g.level() >= 1);
    }
    {
        Governor g;                                                              // the dead band: between exit and enter nothing moves
        for (int i = 0; i < 200; ++i) g.update(1.2f, 5);
        const int lv = g.level(); CHECK(lv > 0);
        for (int i = 0; i < 30000; ++i) g.update(0.72f, 5);
        CHECK(g.level() == lv);
        for (int i = 0; i < 30000; ++i) g.update(0.3f, 5);                       // clearly idle: restores, one step per exitBlocks
        CHECK(g.level() == 0);
    }
    {
        Governor g;                                                              // a cap of 0 means never climb; a shrinking cap clamps
        for (int i = 0; i < 1000; ++i) g.update(1.5f, 0);
        CHECK(g.level() == 0);
        for (int i = 0; i < 1000; ++i) g.update(1.5f, 6);
        CHECK(g.level() == 6);
        g.update(1.5f, 2); CHECK(g.level() == 2);
    }
    {
        Governor g; int changes = 0, last = 0;                                   // a load that swings across the band every 100 blocks must not thrash
        for (int i = 0; i < 40000; ++i) {
            const float load = ((i / 100) % 2) ? 0.9f : 0.5f;
            g.update(load, 8);
            if (g.level() != last) { ++changes; last = g.level(); }
        }
        CHECK(changes < 2 * 8 + 4);
    }
    {   // #408 (K4 full mix): the smoothed load is low but onset blocks peak near panic, and the amp step is ~0.09 of a block. Giving it back
        // overran on the next onset, climbed, and repeated about once a second. A spike every 700 blocks, 60 s of blocks:
        auto plant = [](int lv, int i) { return (lv == 0 ? 0.63f : 0.53f) + (i % 700 == 699 ? 0.35f : 0.0f); };
        auto run = [&](Governor& g, float giveBack, int blocks, int& changes, int& overruns, bool spikes = true) {
            int last = g.level(); changes = overruns = 0;
            for (int i = 0; i < blocks; ++i) {
                const float load = spikes ? plant(g.level(), i) : (g.level() == 0 ? 0.40f : 0.31f);
                if (load >= 0.97f) ++overruns;
                g.update(load, 3, g.level() > 0 ? giveBack : 0.0f);
                if (g.level() != last) { ++changes; last = g.level(); }
            }
        };
        GovernorConfig old; old.peakExit = 10.0f; old.maxBackoff = 0;            // the governor before: judged on the smoothed load alone
        Governor before(old); int ch = 0, ov = 0;
        run(before, 0.09f, 82700, ch, ov);
        CHECK(ch > 40 && ov > 20);                                               // it flaps: the K4 shape
        Governor g; run(g, 0.09f, 82700, ch, ov);
        CHECK(ch == 1 && ov == 1 && g.level() == 1);                             // one climb on the first peak, then it holds the step
        run(g, 0.09f, 20000, ch, ov, false);                                     // the peaks stop: it gives the step back once they fade
        CHECK(g.level() == 0 && ov == 0);
        Governor u; run(u, 0.0f, 82700, ch, ov);                                 // a caller that under-states the step: the backoff still
        CHECK(ov <= 6);                                                          // spaces the flaps out (1+2+4+8+16 s of waits)
    }
    {   // K9: a block is late from about 93%, so 91% panics; and so does a step line the caller sees coming, before any block was dear
        Governor g; g.update(0.91f, 8, 0.0f, 3); CHECK(g.level() == 3);
        Governor h; h.update(0.60f, 8, 0.0f, 2, 0.95f); CHECK(h.level() == 2);
        for (int i = 0; i < 8000; ++i) h.update(0.40f, 8, 0.05f, 1, 0.84f);      // nothing is given back into a line that would not fit
        CHECK(h.level() == 2);
        for (int i = 0; i < 160000; ++i) h.update(0.40f, 8, 0.05f, 1, 0.50f);    // the dear lines are over
        CHECK(h.level() == 0);
    }
    {   // one heavy bar took 40 rungs, then the song plays at a third of a block: all of it is back in 20 s, not one rung a second
        Governor g;
        for (int i = 0; i < 40; ++i) g.update(1.1f, 60, 0.0f, 20);
        const int deep = g.level(); CHECK(deep >= 40);
        int i = 0; while (g.level() > 0 && i < 1000000) { g.update(0.35f, 60, 0.02f); ++i; }
        CHECK(i < 20 * 1378);
        Governor h;                                                              // with peaks near the line it stays one a second: a step can be what fills a block
        h.update(0.95f, 60, 0.0f, 20);
        for (int j = 0; j < 8000; ++j) h.update(j % 100 ? 0.50f : 0.76f, 60, 0.02f);
        CHECK(h.level() >= 20 - 8000 / 1400);
    }
}

// The sound made one block ahead: the governor fed as Instrument feeds it, each rung off every block. A block is late two blocks after its turn.
struct Ahead {
    static constexpr uint32_t kBudget = 10000;
    static constexpr float kStep = 0.05f;   // what a rung saves of a block
    Governor g;
    audio::AheadLoad load;
    uint32_t behind = 0;
    int late = 0, deepest = 0;
    void play(int blocks, const std::function<float(int)>& cost) {
        for (int b = 0; b < blocks; ++b) {
            const float once = kStep * audio::AheadLoad::kOnce;
            g.update(load.block(), 60, once, 1 + (int)((load.block() - g.config().peakExit) / once), 0.0f, load.steady());
            deepest = std::max(deepest, g.level());
            const uint32_t took = (uint32_t)(std::max(0.05f, cost(b) - kStep * (float)g.level()) * (float)kBudget);
            behind = (behind > kBudget ? behind - kBudget : 0) + took;
            late += behind > 2 * kBudget;
            load.add(took, behind, kBudget);
        }
    }
};

static void testAhead() {
    {
        Ahead a;   // a dense song's dear steps: 130% once every 100 blocks over a mean under 60% costs nothing. Judged block by block it does
        a.play(40000, [](int b) { return b % 100 ? 0.55f : 1.30f; });
        CHECK(a.late == 0 && a.deepest == 0);
        Governor g;
        for (int b = 0; b < 1000; ++b) g.update(b % 100 ? 0.55f : 1.30f, 60);
        CHECK(g.level() > 0);
    }
    {
        Ahead a;   // too much in every block, from one to the next: enough is given up before the spare has run out
        a.play(400, [](int) { return 0.55f; });
        a.play(400, [](int) { return 1.20f; });
        CHECK(a.late == 0 && a.deepest > 4);
        a.play(60000, [](int) { return 0.55f; });
        CHECK(a.g.level() == 0);   // and all of it comes back
    }
    {
        Ahead a;   // no block is dear, but the sound would leave the screen a tenth: it settles where the screen keeps its quarter, and stays there
        a.play(20000, [](int) { return 0.90f; });
        const int at = a.g.level();
        const float left = 0.90f - Ahead::kStep * (float)at;
        CHECK(a.late == 0 && left <= 0.75f && left > 0.60f);
        a.play(60000, [](int) { return 0.90f; });
        CHECK(a.g.level() == at && a.deepest == at);
    }
}

int main() {
    testAhead();
    testCosts();
    testSignature();
    testLadder();
    testLadderOrder();
    testGovernor();
    std::printf("%d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
