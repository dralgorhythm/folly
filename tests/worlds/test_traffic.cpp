// Traffic (W08): the stream's bounds (TrafficBounds.h) per preset over 3 seeds, the contract rules (channel gap, velocity,
// Energy subset, CYCLE loops, Mischief re-rolls), the model's own rules (a car never runs into the one ahead, knob turns keep
// the ring whole), the face and the scene on a garbled copy, hit goldens (every preset x Mischief 0 and 48 x 3 seeds x 16
// bars) and the host cost per tick. The same binary runs under WASM (node) against the same golden file.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <string>
#include <vector>

#include "GrooveProxy.h"
#include "TrafficBounds.h"
#include "gfx/Canvas.h"
#include "worlds/Registry.h"
#include "worlds/Traffic.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace worlds;
using groove::Hits;
constexpr uint32_t kSeeds[bounds::kSeeds] = {1, 0xC0FFEE, 20261219};

static const uint8_t* preset(int p) { return traffic::kPreset[p].knobs; }
static const char* name(int p) { return traffic::kPreset[p].name; }
static const traffic::State& stateOf(const Slot& s) { return *reinterpret_cast<const traffic::State*>(s.state); }

// The ring is whole: cars on distinct cells of the road, in order round it (the gaps add up to the free cells).
static bool ringWhole(const traffic::State& st) {
    if (st.n < 1 || st.n > traffic::kMaxCars || st.road < traffic::kMinRoad || st.road > traffic::kMaxRoad) return false;
    int free = 0;
    for (int i = 0; i < st.n; ++i) {
        if (st.pos[i] >= st.road) return false;
        const int ahead = st.pos[i + 1 < st.n ? i + 1 : 0];
        free += st.n == 1 ? st.road - 1 : (ahead - st.pos[i] - 1 + 2 * st.road) % st.road;
    }
    return free == st.road - st.n;
}

struct Run {
    Hits hits;
    std::vector<uint16_t> tension, phase, spread;   // per step
    int mischiefTicks = 0;
    uint32_t dropped = 0;
    bool whole = true;
};

static Run run(const uint8_t* knobs, uint32_t seed, int bars, uint8_t mischief = 0, uint8_t cycle = 0) {
    Run r;
    Slot s;
    start(s, &traffic::kDesc, seed, knobs);
    s.mischief = mischief;
    setCycle(s, cycle);
    TimedHit h[64];
    for (Tick t = 0; t < (Tick)bars * kTicksPerBar; ++t) {
        const int n = worlds::tick(s, t, h, 64);
        for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        if (t % cap::kTicksPerStep == 0) {
            r.tension.push_back(s.readings[0]);
            r.phase.push_back(s.readings[1]);
            r.spread.push_back(s.readings[2]);
            r.whole = r.whole && ringWhole(stateOf(s));
        }
        r.mischiefTicks += s.mischiefFired;
    }
    r.dropped = s.dropped;
    return r;
}

static int perFlagPerBar(const Run& r, int flags, int bars) { return (int)r.hits.size() / (flags * bars); }

// "With no noise it is a fixed loop": the road's state repeats; the free-flowing presets loop from the start, in
// ROAD / gcd(ROAD, LIMIT) steps.
static void testFixedLoop() {
    for (int p = 0; p < traffic::kPresets; ++p)
        for (uint32_t seed : kSeeds) {
            Slot s;
            start(s, &traffic::kDesc, seed, preset(p));
            TimedHit h[64];
            std::map<std::string, int> seen;
            int period = -1, from = -1;
            for (int step = 0; step <= bounds::kLoopBars * cap::kStepsPerBar && period < 0; ++step) {
                const traffic::State& st = stateOf(s);
                std::string key((const char*)st.pos, st.n);
                key.append((const char*)st.vel, st.n);
                auto it = seen.find(key);
                if (it != seen.end()) { period = step - it->second; from = it->second; break; }
                seen[key] = step;
                for (int i = 0; i < cap::kTicksPerStep; ++i) worlds::tick(s, (Tick)(step * cap::kTicksPerStep + i), h, 64);
            }
            CHECK(period > 0 && period <= bounds::kLoopBars * cap::kStepsPerBar, "%s seed %u: no loop within %d bars", name(p), seed, bounds::kLoopBars);
            const int L = traffic::road(preset(p)[traffic::kRoad]), v = traffic::limit(preset(p)[traffic::kLimit]);
            if (p == traffic::kLane || p == traffic::kRingRoad) {
                int g = L, b = v;
                while (b) { const int t = g % b; g = b; b = t; }
                CHECK(period == L / g && period <= bounds::kFreeLoopBars * cap::kStepsPerBar && from < cap::kStepsPerBar,
                      "%s seed %u: free flow loops in %d steps from step %d, not ROAD / gcd = %d", name(p), seed, period, from, L / g);
            }
            if (seed == kSeeds[0]) printf("  %-10s Mischief 0: the road loops every %d steps (from step %d)\n", name(p), period, from);
        }
}

static void testDensity() {
    for (int p = 0; p < traffic::kPresets; ++p)
        for (uint32_t seed : kSeeds) {
            const Run r = run(preset(p), seed, bounds::kBars);
            const int flags = traffic::sensors(preset(p)[traffic::kSensors]);
            const int d = perFlagPerBar(r, flags, bounds::kBars);
            int lo = bounds::kBusyMin, hi = bounds::kBusyMax;
            if (p == traffic::kLane) lo = bounds::kLaneMin, hi = bounds::kLaneMax;
            if (p == traffic::kRushHour) lo = bounds::kRushMin, hi = bounds::kRushMax;
            CHECK(d >= lo && d <= hi, "%s seed %u: %d hits a flag a bar, not %d..%d", name(p), seed, d, lo, hi);
            for (int j = 0; j < flags; ++j) CHECK(groove::hitsIn(r.hits, bounds::kBars - 1, j) > 0, "%s seed %u: flag %d silent", name(p), seed, j + 1);
            for (const groove::Hit& h : r.hits) CHECK(h.channel < flags, "%s: a hit on flag %u of %d", name(p), h.channel + 1, flags);
            if (seed == kSeeds[0]) printf("  %-10s %d hits a flag a bar (%d flags)\n", name(p), d, flags);
        }
}

static void testOffGrid() {
    for (uint32_t seed : kSeeds) {
        const Run r = run(preset(traffic::kRushHour), seed, bounds::kBars);
        int off = 0;
        for (const groove::Hit& h : r.hits) off += h.tick % cap::kTicksPerStep != 0;
        CHECK(off * 100 >= bounds::kOffGridPct * (int)r.hits.size(), "Rush Hour seed %u: %d of %zu hits off the 16th", seed, off, r.hits.size());
        uint8_t k[kKnobs];
        memcpy(k, preset(traffic::kRushHour), kKnobs);
        k[traffic::kLimit] = 0;
        for (uint8_t m : {(uint8_t)0, (uint8_t)127}) {
            const Run one = run(k, seed, bounds::kBars, m);
            for (const groove::Hit& h : one.hits) CHECK(h.tick % cap::kTicksPerStep == 0, "LIMIT 1 seed %u: a pass at tick %u, off the 16th", seed, h.tick);
            CHECK(!one.hits.empty(), "LIMIT 1 seed %u: silent", seed);
        }
    }
}

static void testJams() {
    for (uint32_t seed : kSeeds) {
        const Run calm = run(preset(traffic::kRushHour), seed, bounds::kBars);
        CHECK(calm.mischiefTicks == 0 && *std::max_element(calm.tension.begin(), calm.tension.end()) == 0, "Rush Hour seed %u Mischief 0: a car stopped",
              seed);
        const Run r = run(preset(traffic::kRushHour), seed, bounds::kBars, bounds::kJamMischief);
        constexpr int kWin = bounds::kJamWindowBars * cap::kStepsPerBar;
        for (int w = 0; w + kWin <= (int)r.tension.size(); w += kWin) {
            const int peak = *std::max_element(r.tension.begin() + w, r.tension.begin() + w + kWin);
            CHECK(peak * 100 >= bounds::kJamTensionPct * 65535, "Rush Hour seed %u: TENSION peaks at %d in bars %d..%d", seed, peak, w / 16, w / 16 + 7);
        }
        int back = 0, fwd = 0;
        for (size_t i = 1; i < r.phase.size(); ++i) {
            if (!r.tension[i] || !r.tension[i - 1] || r.phase[i] == r.phase[i - 1]) continue;
            const int16_t d = (int16_t)(r.phase[i] - r.phase[i - 1]);
            if (d < 0 && d > -16384) ++back;
            else if (d > 0 && d < 16384) ++fwd;
        }
        CHECK(back >= bounds::kBackShareDiv * fwd && back > 0, "Rush Hour seed %u: the jam's tail went back %d times, forward %d", seed, back, fwd);
        if (seed == kSeeds[0]) printf("  Rush Hour Mischief %d: jam tail back %d, forward %d\n", bounds::kJamMischief, back, fwd);
    }
}

static void testContract() {
    for (int p = 0; p < traffic::kPresets; ++p)
        for (uint8_t m : {(uint8_t)0, (uint8_t)127})
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, bounds::kBars, m);
                CHECK(r.dropped == 0, "%s seed %u Mischief %u: the host dropped %u", name(p), seed, m, r.dropped);
                CHECK(r.whole, "%s seed %u Mischief %u: the ring broke", name(p), seed, m);
                for (int ch = 0; ch < traffic::kChannels; ++ch)
                    CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kMinSameChannelGap, "%s seed %u ch %d gap %d", name(p), seed, ch,
                          groove::minSameChannelGap(r.hits, ch));
                for (const groove::Hit& h : r.hits) CHECK(h.vel >= 1 && h.vel <= 127 && h.rank < cap::kRanks && h.value <= 127, "%s: vel %u rank %u", name(p), h.vel, h.rank);
            }
    CHECK(traffic::kDesc.stateBytes <= cap::kWorldBytes && traffic::kDesc.channels <= cap::kWorldChannels, "caps");
}

// Turning every knob, every step, through its whole travel: the ring stays whole, nothing is dropped, cars keep the gap.
static void testKnobSweep() {
    Slot s;
    start(s, &traffic::kDesc, kSeeds[2], preset(traffic::kRingRoad));
    s.mischief = 40;
    TimedHit h[64];
    bool whole = true;
    Hits all;
    for (Tick t = 0; t < 64 * kTicksPerBar; ++t) {
        if (t % cap::kTicksPerStep == 0) {
            const uint32_t step = t / cap::kTicksPerStep;
            s.knobs[traffic::kCars] = (uint8_t)(step * 5 % 128);
            s.knobs[traffic::kRoad] = (uint8_t)(step * 3 % 128);
            s.knobs[traffic::kLimit] = (uint8_t)(step * 7 % 128);
            s.knobs[traffic::kSensors] = (uint8_t)(step * 11 % 128);
        }
        const int n = worlds::tick(s, t, h, 64);
        for (int i = 0; i < n; ++i) all.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        whole = whole && ringWhole(stateOf(s));
        const traffic::State& st = stateOf(s);
        CHECK(st.n == traffic::cars(s.knobs[traffic::kCars], st.road) || t % cap::kTicksPerStep != 0, "CARS not followed at tick %u", t);
    }
    CHECK(whole, "a knob turn broke the ring");
    CHECK(s.dropped == 0, "the host dropped %u in the sweep", s.dropped);
    for (int ch = 0; ch < traffic::kChannels; ++ch) CHECK(groove::minSameChannelGap(all, ch) >= bounds::kMinSameChannelGap, "sweep ch %d gap", ch);
}

// Energy: a pass's rank is its car's, so every rank sounds, and a lower Energy hears fewer of the same passes.
static void testEnergySubset() {
    const Run r = run(preset(traffic::kRingRoad), kSeeds[1], bounds::kBars);
    int ranks[cap::kRanks] = {};
    for (const groove::Hit& h : r.hits) ++ranks[h.rank];
    for (int k = 0; k < cap::kRanks; ++k) CHECK(ranks[k] > 0, "no hits of rank %d", k);
    // A hit's rank is a pure function of its car, so a lower Energy hears a subset of the same passes (the host's threshold).
}

static void testRingSilence() {
    for (uint32_t seed : kSeeds) {
        const Run r = run(preset(traffic::kRingRoad), seed, bounds::kBars);
        const int gap = groove::longestSilence(r.hits, kTicksPerBar, (uint32_t)bounds::kBars * kTicksPerBar);
        CHECK(gap <= bounds::kRingSilenceTicks, "Ring Road seed %u: %d ticks silent", seed, gap);
    }
}

static void testCycleLoops() {
    for (int p = 0; p < traffic::kPresets; ++p)
        for (uint8_t cyc : {(uint8_t)1, (uint8_t)2, (uint8_t)4}) {
            const int bars = 4 * std::max<int>(cyc, 4);
            const Run r = run(preset(p), kSeeds[0], bars, 0, cyc);
            const Tick len = (Tick)cyc * kTicksPerBar;
            std::vector<std::string> per(bars / cyc);
            for (const groove::Hit& h : r.hits) per[h.tick / len] += std::to_string(h.tick % len) + "." + std::to_string(h.channel) + "." + std::to_string(h.vel) + ";";
            for (size_t i = 1; i < per.size(); ++i) CHECK(per[i] == per[0], "%s CYCLE %d: loop %zu differs", name(p), cyc, i);
        }
    const Run m = run(preset(traffic::kRushHour), kSeeds[0], 16, 64, 2);
    CHECK(m.mischiefTicks > 0, "Mischief 64 never fired");
    std::string a, b;
    for (const groove::Hit& h : m.hits) (h.tick / (2 * kTicksPerBar) % 2 ? b : a) += std::to_string(h.tick % (2 * kTicksPerBar)) + "." + std::to_string(h.channel) + ",";
    CHECK(a != b, "Mischief 64 with CYCLE 2: loops identical");
}

// The demo deputy's additions (kernel-bounds.md, 2026-12-21).
static int span(const std::vector<uint16_t>& v, size_t a, size_t b) {
    const auto lo = std::min_element(v.begin() + a, v.begin() + b), hi = std::max_element(v.begin() + a, v.begin() + b);
    return (int)*hi - (int)*lo;
}

static void testDeputyAdditions() {
    constexpr size_t kWin = bounds::kReadingWindowBars * cap::kStepsPerBar;
    constexpr int kMove = bounds::kReadingMovePct * 65535 / 100;
    for (uint32_t seed : kSeeds) {
        // Energy subset, exact: the hits at rank <= r are those at rank <= r + 1 less the rank r + 1 ones, same ticks and channels.
        const Run e = run(preset(traffic::kRushHour), seed, bounds::kBars, bounds::kJamMischief);
        for (int r = 0; r + 1 < cap::kRanks; ++r) {
            Hits lo, hi;
            for (const groove::Hit& h : e.hits) {
                if (sounds(h.rank, (uint8_t)r)) lo.push_back(h);
                if (sounds(h.rank, (uint8_t)(r + 1))) hi.push_back(h);
            }
            size_t j = 0;
            for (const groove::Hit& h : hi)
                if (j < lo.size() && lo[j].tick == h.tick && lo[j].channel == h.channel) ++j;
            CHECK(j == lo.size() && lo.size() <= hi.size(), "seed %u: Energy %d is not a subset of %d", seed, r, r + 1);
        }
        // Each reading moves >= 15% over 8 bars (Rush Hour with Mischief); SPREAD in every 8 bars.
        for (size_t w = 0; w + kWin <= e.tension.size(); w += kWin) {
            CHECK(span(e.spread, w, w + kWin) >= kMove, "Rush Hour seed %u: SPREAD moved %d in bars %zu..", seed, span(e.spread, w, w + kWin), w / 16);
            CHECK(span(e.tension, w, w + kWin) >= kMove, "Rush Hour seed %u: TENSION moved %d in bars %zu..", seed, span(e.tension, w, w + kWin), w / 16);
            CHECK(span(e.phase, w, w + kWin) >= kMove, "Rush Hour seed %u: PHASE moved %d in bars %zu..", seed, span(e.phase, w, w + kWin), w / 16);
        }
        // Free flow at Mischief 0: TENSION exactly 0.
        for (int p : {(int)traffic::kLane, (int)traffic::kRingRoad}) {
            const Run f = run(preset(p), seed, bounds::kBars);
            CHECK(*std::max_element(f.tension.begin(), f.tension.end()) == 0, "%s seed %u: a car stopped in free flow", name(p), seed);
        }
        // Velocity carries speed.
        uint8_t k[kKnobs];
        memcpy(k, preset(traffic::kRushHour), kKnobs);
        int mean[2] = {};
        for (int i = 0; i < 2; ++i) {
            k[traffic::kLimit] = i ? 127 : 0;
            const Run v = run(k, seed, bounds::kBars);
            long sum = 0;
            for (const groove::Hit& h : v.hits) sum += h.vel;
            mean[i] = v.hits.empty() ? 0 : (int)(sum / (long)v.hits.size());
        }
        CHECK(mean[1] >= mean[0] + bounds::kLimitVelGap, "seed %u: mean velocity at LIMIT 5 %d vs LIMIT 1 %d", seed, mean[1], mean[0]);
        if (seed == kSeeds[0]) printf("  readings over 8 bars (Rush Hour, Mischief %d): TENSION %d, PHASE %d, SPREAD %d of 65535; velocity LIMIT 1 %d, LIMIT 5 %d\n",
                                      bounds::kJamMischief, span(e.tension, 0, kWin), span(e.phase, 0, kWin), span(e.spread, 0, kWin), mean[0], mean[1]);
    }
}

static void testRegistry() {
    CHECK(find(core::unit::Traffic) == &traffic::kDesc, "registry row");
    const core::UnitId kCommitted[] = {core::unit::Transport, core::unit::Fireflies, core::unit::Aftershock, core::unit::Sandpile, core::unit::Traffic};
    for (core::UnitId id : kCommitted) CHECK(find(id) != nullptr, "committed world id %u missing", id);
}

static void testFace() {
    alignas(8) static uint8_t arena[65536];
    static uint16_t strip[gfx::kWidth * 16];
    gfx::Canvas c(arena, sizeof arena);
    uint8_t k[kKnobs];
    memcpy(k, preset(traffic::kRushHour), kKnobs);
    k[traffic::kCars] = 127;   // the most cars: the dearest scene
    Slot s;
    start(s, &traffic::kDesc, 3, k);
    s.mischief = 64;
    TimedHit h[64];
    for (Tick t = 0; t < 4 * kTicksPerBar + 7; ++t) worlds::tick(s, t, h, 64);
    const WorldRect area{300, 100, 360, 340}, page{0, 0, gfx::kWidth, gfx::kHeight};
    size_t worstDraw = 0, worstFace = 0;
    for (int garble = 0; garble < 2; ++garble) {
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (garble) {
            auto* st = reinterpret_cast<traffic::State*>(copy);
            st->n = 200;
            st->road = 3;
            st->flags = 99;
            st->sheepAt = 0xFF;
            st->sheepAge = 1;
            memset(st->pos, 0xFF, sizeof st->pos);
            memset(st->vel, 0xFF, sizeof st->vel);
        }
        for (int which = 0; which < 2; ++which) {
            c.begin(0);
            FaceIn in{copy, s.knobs, {}, 0, kNoChannel, 0, 0xF0A030, {0xc8602e}};
            if (which) traffic::kDesc.face(in, c, page);
            else traffic::kDesc.draw(copy, c, area, 0xF0A030);
            CHECK(!c.overflowed(), "%s overflowed the arena", which ? "scene" : "face");
            (which ? worstFace : worstDraw) = std::max(which ? worstFace : worstDraw, c.used());
            int lit = 0;
            for (int y0 = 0; y0 < gfx::kHeight; y0 += 16) {
                c.raster(strip, y0, 16);
                for (int i = 0; i < gfx::kWidth * 16; ++i) lit += strip[i] != 0;
            }
            CHECK(lit > 0, "the %s drew nothing", which ? "scene" : "face");
        }
    }
    // cars move inside a step, not once a step: a quarter of the way through it the scene has changed, with no flag, sheep or step in between
    uint32_t sig[2][gfx::kHeight / 20 * (gfx::kWidth / 32)];
    k[traffic::kCars] = 0;   // one car
    start(s, &traffic::kDesc, 3, k);
    for (Tick t = 0; t < cap::kTicksPerStep + 1; ++t) worlds::tick(s, t, h, 64);
    for (int i = 0; i < 2; ++i) {
        c.begin(0);
        traffic::kDesc.face(FaceIn{s.state, s.knobs, {}, 0, kNoChannel, 0, 0xF0A030, {}}, c, page);
        c.signatures(sig[i], 32, 20, gfx::kWidth / 32, gfx::kHeight / 20);
        for (Tick t = 0; t < cap::kTicksPerStep / 4; ++t) worlds::tick(s, cap::kTicksPerStep + 1 + t, h, 64);
    }
    CHECK(memcmp(sig[0], sig[1], sizeof sig[0]) != 0, "a car stands still inside its step");
    printf("  face: %zu B of commands a frame; scene: %zu B (24 cars, the sheep)\n", worstDraw, worstFace);
}

static uint64_t hashOf(const Hits& hs) {   // FNV-1a over every hit of a run
    uint64_t x = 1469598103934665603ull;
    auto mix = [&](uint32_t v) { for (int i = 0; i < 4; ++i) { x ^= (v >> (8 * i)) & 255; x *= 1099511628211ull; } };
    for (const groove::Hit& h : hs) { mix(h.tick); mix((uint32_t)h.channel << 24 | h.vel << 16 | h.value << 8 | h.rank); }
    return x;
}

static void testGoldens(const char* path) {
    std::string now;
    for (int p = 0; p < traffic::kPresets; ++p)
        for (uint8_t mischief : {(uint8_t)0, (uint8_t)48})
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, bounds::kGoldenBars, mischief);
                char line[128];
                snprintf(line, sizeof line, "%s|%u|%u|%zu|%016llx\n", name(p), mischief, seed, r.hits.size(), (unsigned long long)hashOf(r.hits));
                now += line;
            }
    if (getenv("DBOY_UPDATE_GOLDEN")) {
        FILE* f = fopen(path, "wb");
        CHECK(f, "cannot write %s", path);
        if (f) { fputs(now.c_str(), f); fclose(f); }
        printf("  wrote %s\n", path);
        return;
    }
    std::string want;
    if (FILE* f = fopen(path, "rb")) {
        char b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)) > 0) want.append(b, n);
        fclose(f);
    }
    CHECK(now == want, "hit goldens differ from %s; got:\n%s", path, now.c_str());
}

static void costPerTick() {   // the most cars at full speed on four flags, Mischief on: the dearest step
    uint8_t k[kKnobs] = {127, 127, 127, 127};
    Slot s;
    start(s, &traffic::kDesc, 7, k);
    s.mischief = 64;
    TimedHit h[64];
    constexpr int kTicks = 64 * kTicksPerBar;
    std::vector<long long> ns(kTicks);
    long long total = 0, worst = 0;
    for (Tick t = 0; t < kTicks; ++t) {
        const auto a = std::chrono::steady_clock::now();
        worlds::tick(s, t, h, 64);
        ns[t] = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count();
        total += ns[t];
        worst = std::max(worst, ns[t]);
    }
    std::sort(ns.begin(), ns.end());
    printf("  cost: Traffic (24 cars, LIMIT 5, 4 flags, Mischief 64) host %lld ns/tick mean, p99 %lld ns, worst %lld ns; state %u B\n", total / kTicks,
           ns[kTicks * 99 / 100], worst, traffic::kDesc.stateBytes);
}

int main() {
    std::string golden = __FILE__;
    golden = golden.substr(0, golden.find_last_of('/') + 1) + "golden/traffic_hits.golden";
    testFixedLoop();
    testDensity();
    testOffGrid();
    testJams();
    testContract();
    testKnobSweep();
    testEnergySubset();
    testRingSilence();
    testCycleLoops();
    testDeputyAdditions();
    testRegistry();
    testFace();
    testGoldens(golden.c_str());
    costPerTick();
    printf(g_fail ? "traffic: %d FAILED\n" : "traffic: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
