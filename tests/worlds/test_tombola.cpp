// Tombola (W07): every preset inside TombolaBounds.h (density, a steady texture or a real scatter, BOUNCE between them),
// SPIN still settles to silence and a heard hit shakes it, exact CYCLE loops at Mischief 0 and Mischief's passes differ,
// the Energy subset rule, the seed only placing the beads, both faces on a garbled copy (and the scene's tiles a frame),
// hit goldens (every preset x 3 seeds x 16 bars, Mischief 0 and 48) and the host cost per tick. The same binary runs
// under WASM (node) against the same golden file.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "GrooveProxy.h"
#include "TombolaBounds.h"
#include "gfx/Canvas.h"
#include "worlds/Registry.h"
#include "worlds/Tombola.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace worlds;
using groove::Hits;
constexpr uint32_t kSeeds[bounds::kSeeds] = {1, 0xC0FFEE, 20261219};

struct Run {
    Hits hits;
    int mischiefTicks = 0;
    uint32_t dropped = 0;
};

struct Heard { Tick tick; uint8_t vel; };

static Run run(const uint8_t* knobs, uint32_t seed, int bars, uint8_t mischief = 0, uint8_t cycle = 0, const std::vector<Heard>& in = {}) {
    Run r;
    Slot s;
    start(s, &tombola::kDesc, seed, knobs);
    s.mischief = mischief;
    setCycle(s, cycle);
    TimedHit h[64];
    size_t next = 0;
    for (Tick t = 0; t < (Tick)bars * kTicksPerBar; ++t) {
        WorldHit heard[4];
        uint8_t nh = 0;
        for (; next < in.size() && in[next].tick == t; ++next) heard[nh++] = WorldHit{0, in[next].vel, 64, 0};
        const int n = worlds::tick(s, t, h, 64, nh ? heard : nullptr, nh);
        for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        r.mischiefTicks += s.mischiefFired;
    }
    r.dropped = s.dropped;
    return r;
}

static const uint8_t* preset(int p) { return tombola::kPreset[p].knobs; }
static const char* name(int p) { return tombola::kPreset[p].name; }

static uint32_t pattern16(const Hits& h, int bar) {   // which 16ths of the bar carry a hit
    uint32_t m = 0;
    for (const groove::Hit& x : h)
        if ((int)(x.tick / kTicksPerBar) == bar) m |= 1u << (x.tick % kTicksPerBar / cap::kTicksPerStep);
    return m;
}
static int loudestIn(const Hits& h, int bar) {
    int v = 0;
    for (const groove::Hit& x : h)
        if ((int)(x.tick / kTicksPerBar) == bar) v = std::max(v, (int)x.vel);
    return v;
}
static int samePct(const Hits& h, int b0, int b1) {   // consecutive bar pairs in [b0, b1) sharing their 16th pattern
    int same = 0;
    for (int b = b0 + 1; b < b1; ++b) same += pattern16(h, b) == pattern16(h, b - 1);
    return b1 - b0 > 1 ? same * 100 / (b1 - b0 - 1) : 0;
}

static void testPresets() {
    for (int p = 0; p < tombola::kPresets; ++p)
        for (uint32_t seed : kSeeds) {
            const Run r = run(preset(p), seed, bounds::kBars);
            CHECK(r.dropped == 0, "%s seed %u: the host dropped %u", name(p), seed, r.dropped);
            int lo = 1 << 30, hi = 0, quietestLoud = 127;
            for (int b = bounds::kSettleBars; b < bounds::kBars; ++b) {
                const int n = groove::hitsIn(r.hits, b, -1);
                lo = std::min(lo, n);
                hi = std::max(hi, n);
                quietestLoud = std::min(quietestLoud, loudestIn(r.hits, b));
            }
            CHECK(lo >= bounds::kHitsMin[p] && hi <= bounds::kHitsMax[p], "%s seed %u: %d..%d hits a bar", name(p), seed, lo, hi);
            const int same = samePct(r.hits, bounds::kSettleBars, bounds::kBars);
            if (p == tombola::kRattle) {
                CHECK(same <= bounds::kScatterSameMaxPct, "%s seed %u: %d%% of bars repeat", name(p), seed, same);
            } else {
                CHECK(hi - lo <= bounds::kSteadySpread, "%s seed %u: %d..%d hits a bar is not steady", name(p), seed, lo, hi);
                CHECK(quietestLoud >= bounds::kLoudestMin, "%s seed %u: a bar whose loudest hit is %d", name(p), seed, quietestLoud);
            }
            for (int ch = 0; ch < tombola::kDesc.channels; ++ch)
                CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kMinSameChannelGap, "%s seed %u ch %d gap", name(p), seed, ch);
            for (const groove::Hit& h : r.hits) CHECK(h.vel >= 1 && h.vel <= 127 && h.rank < cap::kRanks && h.value <= 127, "%s: hit out of range", name(p));
            if (seed == kSeeds[0]) printf("  %-10s %2d..%2d hits a bar, %3d%% bars repeat their 16ths, loudest >= %d\n", name(p), lo, hi, same, quietestLoud);
        }
}

static void testBounceIsTheKnob() {
    uint8_t k[kKnobs];
    memcpy(k, preset(tombola::kTumble), kKnobs);
    for (uint32_t seed : kSeeds) {
        k[tombola::kBounce] = bounds::kBounceLow;
        const Run lo = run(k, seed, bounds::kBars);
        k[tombola::kBounce] = bounds::kBounceHigh;
        const Run hi = run(k, seed, bounds::kBars);
        const int nLo = (int)lo.hits.size(), nHi = (int)hi.hits.size();
        const int sLo = samePct(lo.hits, bounds::kSettleBars, bounds::kBars), sHi = samePct(hi.hits, bounds::kSettleBars, bounds::kBars);
        CHECK(nHi > nLo, "seed %u: BOUNCE 127 gives %d hits, BOUNCE 0 %d", seed, nHi, nLo);
        CHECK(sHi < sLo || sLo == 0, "seed %u: BOUNCE 127 repeats %d%% of bars, BOUNCE 0 %d%%", seed, sHi, sLo);
        if (seed == kSeeds[0]) printf("  BOUNCE 0: %d hits, %d%% repeat; BOUNCE 127: %d hits, %d%% repeat\n", nLo, sLo, nHi, sHi);
    }
}

static void testStillAndShake() {
    uint8_t k[kKnobs];
    memcpy(k, preset(tombola::kTumble), kKnobs);
    k[tombola::kSpin] = 64;
    CHECK(tombola::spin(64).dir == 0, "SPIN 64 is not still");
    for (uint32_t seed : kSeeds) {
        const Run r = run(k, seed, 8);
        for (const groove::Hit& h : r.hits) CHECK(h.tick < (Tick)bounds::kStillQuietBar * kTicksPerBar, "seed %u: still, but a hit at tick %u", seed, h.tick);
        const Tick at = 5 * kTicksPerBar;
        const Run s = run(k, seed, 8, 0, 0, {{at, 127}});
        bool shook = false;
        for (const groove::Hit& h : s.hits) shook |= h.tick >= at && h.tick < at + bounds::kShakeWithinTicks;
        CHECK(shook, "seed %u: a heard hit did not shake the table", seed);
    }
}

static void testCycleLoops() {
    for (int p = 0; p < tombola::kPresets; ++p)
        for (uint8_t cyc : {(uint8_t)1, (uint8_t)2, (uint8_t)4}) {
            const Run r = run(preset(p), kSeeds[1], bounds::kBars, 0, cyc);
            const Tick len = cyc * kTicksPerBar;
            std::vector<std::string> per(bounds::kBars / cyc);
            for (const groove::Hit& h : r.hits)
                per[h.tick / len] += std::to_string(h.tick % len) + "." + std::to_string(h.channel) + "." + std::to_string(h.vel) + ";";
            for (size_t i = 1; i < per.size(); ++i) CHECK(per[i] == per[0], "%s CYCLE %d: cycle %zu differs", name(p), cyc, i);
        }
    const Run m = run(preset(tombola::kTumble), kSeeds[0], bounds::kBars, 64, 2);
    CHECK(m.mischiefTicks > 0, "Mischief 64 never fired");
    std::vector<std::string> per(bounds::kBars / 2);
    for (const groove::Hit& h : m.hits) per[h.tick / (2 * kTicksPerBar)] += std::to_string(h.tick % (2 * kTicksPerBar)) + "." + std::to_string(h.vel) + ",";
    int differ = 0;
    for (size_t i = 1; i < per.size(); ++i) differ += per[i] != per[0];
    CHECK(differ > 0, "Mischief 64 with CYCLE 2: every pass the same");
    const Run quiet = run(preset(tombola::kTumble), kSeeds[0], bounds::kBars, 0);
    CHECK(quiet.mischiefTicks == 0, "Mischief 0 fired");
}

static void testEnergySubset() {
    for (int p = 0; p < tombola::kPresets; ++p) {
        const Run r = run(preset(p), kSeeds[2], bounds::kBars);
        int ranks[cap::kRanks] = {};
        for (const groove::Hit& h : r.hits) ranks[h.rank]++;
        for (int e = 0; e + 1 < cap::kRanks; ++e)
            for (const groove::Hit& h : r.hits)
                if (sounds(h.rank, (uint8_t)e)) CHECK(sounds(h.rank, (uint8_t)(e + 1)), "Energy %d hit missing at %d", e, e + 1);
        int used = 0;
        for (int x : ranks) used += x > 0;
        CHECK(used >= bounds::kRanksMin, "%s: only %d ranks", name(p), used);
        // rank is a function of velocity alone (the host's Energy threshold relies on it)
        for (const groove::Hit& a : r.hits)
            for (const groove::Hit& b : r.hits)
                if (a.vel == b.vel) CHECK(a.rank == b.rank, "%s: vel %d has ranks %d and %d", name(p), a.vel, a.rank, b.rank);
        printf("  %-10s ranks %d %d %d %d\n", name(p), ranks[0], ranks[1], ranks[2], ranks[3]);
    }
}

static void testSeed() {
    for (int p = 0; p < tombola::kPresets; ++p) {
        const Run a = run(preset(p), kSeeds[0], bounds::kBars), b = run(preset(p), kSeeds[2], bounds::kBars);
        const int bars = bounds::kBars - 4;
        int na = 0, nb = 0;
        for (const groove::Hit& h : a.hits) na += h.tick >= 4 * (Tick)kTicksPerBar;
        for (const groove::Hit& h : b.hits) nb += h.tick >= 4 * (Tick)kTicksPerBar;
        CHECK(abs(na - nb) * 100 <= bounds::kSeedHitsTolPct * std::max(na, nb), "%s: seeds give %d and %d hits over %d bars", name(p), na, nb, bars);
        const Run again = run(preset(p), kSeeds[0], bounds::kBars);
        CHECK(again.hits.size() == a.hits.size() && std::equal(a.hits.begin(), a.hits.end(), again.hits.begin(), [](const groove::Hit& x, const groove::Hit& y) {
                  return x.tick == y.tick && x.vel == y.vel && x.channel == y.channel && x.value == y.value && x.rank == y.rank;
              }), "%s: a second run differs", name(p));
    }
}

static void testKnobMaps() {
    for (int k = 0; k < 128; ++k) {
        const tombola::Spin s = tombola::spin((uint8_t)k);
        CHECK((s.dir == 0) == (k >= 61 && k <= 67), "SPIN %d still %d", k, s.dir == 0);
        CHECK(s.period > 0 && kTicksPerBar * 2 % s.period == 0, "SPIN %d period %u off the 2-bar grid", k, s.period);
        CHECK(tombola::balls((uint8_t)k) >= 1 && tombola::balls((uint8_t)k) <= tombola::kMaxBalls, "BALLS %d", k);
        CHECK(tombola::bounceQ8((uint8_t)k) < 256 && tombola::gravityQ4((uint8_t)k) > 0, "BOUNCE / GRAVITY %d", k);
    }
    CHECK(tombola::spin(0).dir == -1 && tombola::spin(127).dir == 1, "SPIN's ends turn opposite ways");
    for (int e = 0; e < tombola::kEdges; ++e) CHECK(tombola::edgeValue(e) == e * 127 / 5, "edge value %d", e);
}

// Every world (research/kernel-bounds.md): each named reading moves at least kReadingMovePct of full scale over 8 bars in at
// least one preset, or a LISTEN on it is dead.
static void testReadingsMove() {
    for (int r = 0; r < cap::kReadings; ++r) {
        int best = 0;
        const char* who = "";
        for (int p = 0; p < tombola::kPresets; ++p) {
            Slot s;
            start(s, &tombola::kDesc, kSeeds[0], preset(p));
            TimedHit h[64];
            int lo = 65535, hi = 0;
            for (Tick t = 0; t < (Tick)(bounds::kSettleBars + bounds::kReadingBars) * kTicksPerBar; ++t) {
                worlds::tick(s, t, h, 64);
                if (t < (Tick)bounds::kSettleBars * kTicksPerBar) continue;
                lo = std::min(lo, (int)s.readings[r]);
                hi = std::max(hi, (int)s.readings[r]);
            }
            const int pct = (hi - lo) * 100 / 65535;
            if (pct > best) { best = pct; who = name(p); }
        }
        CHECK(best >= bounds::kReadingMovePct, "%s moves only %d%% in any preset", tombola::kDesc.readingName[r], best);
        printf("  %-8s moves %d%% (%s)\n", tombola::kDesc.readingName[r], best, who);
    }
}

static void testRegistry() {
    CHECK(find(core::unit::Tombola) == &tombola::kDesc, "registry row");
    CHECK(tombola::kDesc.stateBytes <= cap::kWorldBytes && tombola::kDesc.channels <= cap::kWorldChannels, "caps");
    const core::UnitId kCommitted[] = {core::unit::Transport, core::unit::Fireflies, core::unit::Aftershock, core::unit::Sandpile, core::unit::Tombola};
    for (core::UnitId id : kCommitted) CHECK(find(id) != nullptr, "committed world id %u missing", id);
}

static void garble(uint8_t* copy) {
    auto* st = reinterpret_cast<tombola::State*>(copy);
    st->n = 200;
    st->angle = 0xFFFFFFFFu;
    st->hitEdge = 99;
    st->hitAge = 0;
    st->hop = 0;
    st->b[0].x = 32767;
    st->b[1].y = -32768;
    st->b[2].vx = -32768;
}

static void testFace() {
    alignas(8) static uint8_t arena[65536];
    alignas(8) static uint8_t arena2[65536];
    static uint16_t strip[gfx::kWidth * 16];
    gfx::Canvas c(arena, sizeof arena), d(arena2, sizeof arena2);
    Slot s;
    start(s, &tombola::kDesc, 3, preset(tombola::kCartwheel));
    TimedHit h[64];
    for (Tick t = 0; t < 2 * kTicksPerBar + 30; ++t) worlds::tick(s, t, h, 64);
    const WorldRect area{300, 100, 360, 340}, page{0, 0, gfx::kWidth, gfx::kHeight};
    int lit = 0;
    size_t small = 0, scene = 0;
    for (int g = 0; g < 2; ++g) {
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (g) garble(copy);
        c.begin(0);
        tombola::kDesc.draw(copy, c, area, 0x9070D0);
        CHECK(!c.overflowed(), "small face overflowed the arena");
        small = std::max(small, c.used());
        for (int y0 = area.y; y0 < area.y + area.h; y0 += 16) {
            c.raster(strip, y0, 16);
            for (int i = 0; i < gfx::kWidth * 16; ++i) lit += strip[i] != 0;
        }
        FaceIn in{};
        in.st = copy;
        in.knobs = s.knobs;
        c.begin(0);
        tombola::kDesc.face(in, c, page);
        CHECK(!c.overflowed(), "scene overflowed the arena");
        scene = std::max(scene, c.used());
        for (int y0 = 0; y0 < gfx::kHeight; y0 += 16) c.raster(strip, y0, 16);
    }
    CHECK(lit > 0, "the small face drew nothing");

    // The scene while playing: tiles (32 x 20, the board's) whose signature moves from one frame to the next, at 30 fps and 120 BPM.
    constexpr int kTw = 32, kTh = 20, kTx = gfx::kWidth / kTw, kTy = gfx::kHeight / kTh;
    static uint32_t sigA[kTx * kTy], sigB[kTx * kTy];
    constexpr int kTicksPerFrame = 2 * kTicksPerBeat / 30;   // 120 BPM: two beats a second
    int worst = 0, total = 0, frames = 0;
    Tick t = 2 * kTicksPerBar;
    start(s, &tombola::kDesc, 3, preset(tombola::kCartwheel));
    for (Tick u = 0; u < t; ++u) worlds::tick(s, u, h, 64);
    for (int f = 0; f < 4 * 30; ++f) {
        for (int i = 0; i < kTicksPerFrame; ++i) worlds::tick(s, t++, h, 64);
        FaceIn in{};
        in.st = s.state;
        in.knobs = s.knobs;
        gfx::Canvas& now = f % 2 ? d : c;
        now.begin(0);
        tombola::kDesc.face(in, now, page);
        now.signatures(f % 2 ? sigB : sigA, kTw, kTh, kTx, kTy);
        if (f) {
            int moved = 0;
            for (int i = 0; i < kTx * kTy; ++i) moved += sigA[i] != sigB[i];
            worst = std::max(worst, moved);
            total += moved;
            ++frames;
        }
    }
    CHECK(worst <= bounds::kSceneTilesMax, "the scene moved %d tiles in a frame", worst);
    printf("  face: %zu B small, %zu B scene; scene tiles a frame while playing: %d mean, %d worst\n", small, scene, total / frames, worst);
}

static uint64_t hashOf(const Hits& hs) {   // FNV-1a over every hit of a run
    uint64_t x = 1469598103934665603ull;
    auto mix = [&](uint32_t v) { for (int i = 0; i < 4; ++i) { x ^= (v >> (8 * i)) & 255; x *= 1099511628211ull; } };
    for (const groove::Hit& h : hs) { mix(h.tick); mix((uint32_t)h.channel << 24 | h.vel << 16 | h.value << 8 | h.rank); }
    return x;
}

static void testGoldens(const char* path) {
    std::string now;
    for (int p = 0; p < tombola::kPresets; ++p)
        for (uint8_t mischief : {(uint8_t)0, (uint8_t)48})
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, bounds::kBars, mischief);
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

static void costPerTick() {   // the dearest preset: eight beads, every pair checked, gravity clicking each step
    uint8_t k[kKnobs];
    memcpy(k, preset(tombola::kDrift), kKnobs);
    k[tombola::kBalls] = 127;
    k[tombola::kBounce] = 110;
    Slot s;
    start(s, &tombola::kDesc, 7, k);
    s.mischief = 64;
    TimedHit h[64];
    constexpr int kTicks = 64 * kTicksPerBar;
    std::vector<long long> ns(kTicks);
    long long total = 0;
    for (Tick t = 0; t < kTicks; ++t) {
        const auto a = std::chrono::steady_clock::now();
        worlds::tick(s, t, h, 64);
        ns[t] = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count();
        total += ns[t];
    }
    std::sort(ns.begin(), ns.end());
    printf("  cost: Tombola (8 beads) host %lld ns/tick mean, p99 %lld ns, over %d ticks; state %u B\n", total / kTicks, ns[kTicks * 99 / 100], kTicks,
           tombola::kDesc.stateBytes);
}

int main() {
    std::string golden = __FILE__;
    golden = golden.substr(0, golden.find_last_of('/') + 1) + "golden/tombola_hits.golden";
    testKnobMaps();
    testPresets();
    testBounceIsTheKnob();
    testStillAndShake();
    testCycleLoops();
    testEnergySubset();
    testSeed();
    testReadingsMove();
    testRegistry();
    testFace();
    testGoldens(golden.c_str());
    costPerTick();
    printf(g_fail ? "tombola: %d FAILED\n" : "tombola: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
