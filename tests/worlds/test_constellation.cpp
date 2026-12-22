// Constellation (W05): the bounds (ConstellationBounds.h) on every preset over 3 seeds x 16 bars, the contract rules, an exact loop
// that ignores the seed, rank by brightness (Energy), TILT as a second seed, the shooting star (Mischief), TENSION ahead of the
// stars, a knob turn that keeps the line's place, CYCLE, both faces on a garbled copy, hit goldens and the host cost per tick.
// The same binary runs under WASM (node) against the same golden file.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ConstellationBounds.h"
#include "GrooveProxy.h"
#include "gfx/Canvas.h"
#include "worlds/Constellation.h"
#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace worlds;
namespace cn = worlds::constellation;
using groove::Hits;
constexpr uint32_t kSeeds[bounds::kSeeds] = {1, 0xC0FFEE, 20261219};
constexpr int kGoldenBars = 16;

static const uint8_t* preset(int p) { return cn::kPreset[p].knobs; }
static const char* name(int p) { return cn::kPreset[p].name; }
static const cn::State& stateOf(const Slot& s) { return *reinterpret_cast<const cn::State*>(s.state); }

struct Run {
    Hits hits;
    std::vector<uint16_t> tension;   // at each step's start
    int mischiefTicks = 0;
    uint32_t dropped = 0;
};

using Turn = void (*)(Tick, uint8_t*);   // may change the knobs before tick t
static Run run(const uint8_t* knobs, uint32_t seed, int bars, uint8_t mischief = 0, uint8_t cycle = 0, Turn turn = nullptr) {
    Run r;
    Slot s;
    start(s, &cn::kDesc, seed, knobs);
    s.mischief = mischief;
    setCycle(s, cycle);
    TimedHit h[64];
    for (Tick t = 0; t < (Tick)bars * kTicksPerBar; ++t) {
        if (turn) turn(t, s.knobs);
        const int n = worlds::tick(s, t, h, 64);
        for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        if (t % cap::kTicksPerStep == 0) r.tension.push_back(s.readings[0]);
        r.mischiefTicks += s.mischiefFired;
    }
    r.dropped = s.dropped;
    return r;
}

static std::string key(const groove::Hit& h, Tick len) {
    return std::to_string(h.tick % len) + "." + std::to_string(h.channel) + "." + std::to_string(h.vel) + "." + std::to_string(h.value) + "." +
           std::to_string(h.rank) + ";";
}

// The bounds, preset by preset.
static void testBounds() {
    int odd = 0;
    for (int p = 0; p < cn::kPresets; ++p) {
        const Tick len = (Tick)cn::cycleSteps(preset(p)) * cap::kTicksPerStep;
        odd += len % kTicksPerBar != 0;
        std::string first;
        for (uint32_t seed : kSeeds) {
            const Run r = run(preset(p), seed, bounds::kBars);
            CHECK(r.dropped == 0, "%s seed %u: the host dropped %u", name(p), seed, r.dropped);
            int total = 0, fewest = 1 << 30;
            for (int b = 0; b < bounds::kBars; ++b) {
                const int n = groove::hitsIn(r.hits, b, -1);
                total += n;
                fewest = std::min(fewest, n);
            }
            const int mean = total / bounds::kBars;
            CHECK(mean >= bounds::kHitsPerBarMeanMin && mean <= bounds::kHitsPerBarMeanMax, "%s: %d hits a bar", name(p), mean);
            CHECK(fewest >= bounds::kHitsPerBarMin, "%s: a bar of %d hits", name(p), fewest);
            const int quiet = groove::longestSilence(r.hits, 0, bounds::kBars * kTicksPerBar);
            CHECK(quiet <= bounds::kLongestSilenceMax, "%s: a silence of %d ticks", name(p), quiet);
            for (const groove::Hit& h : r.hits) CHECK(h.tick % bounds::kGridTicks == 0, "%s: a hit off the grid at %u", name(p), h.tick);
            // an exact loop: each cycle's hits are the first's
            std::map<Tick, std::string> per;
            for (const groove::Hit& h : r.hits) per[h.tick / len] += key(h, len);
            const Tick whole = (Tick)bounds::kBars * kTicksPerBar / len;
            for (Tick c = 1; c < whole; ++c) CHECK(per[c] == per[0], "%s: cycle %u differs from the first", name(p), c);
            std::string all;
            for (const groove::Hit& h : r.hits) all += key(h, 1u << 30);
            if (seed == kSeeds[0]) first = all;
            else CHECK(all == first, "%s: seed %u changed the sky", name(p), seed);
            if (seed == kSeeds[0])
                printf("  %s: cycle %d steps (%u.%02u bars), %d hits a bar (fewest %d), longest silence %d ticks\n", name(p), cn::cycleSteps(preset(p)),
                       len / kTicksPerBar, len % kTicksPerBar * 100 / kTicksPerBar, mean, fewest, quiet);
        }
    }
    CHECK(odd >= bounds::kOddCyclesMin, "only %d presets have a cycle off the bar", odd);
}

static void testContract() {
    for (int p = 0; p < cn::kPresets; ++p)
        for (uint8_t m : {(uint8_t)0, (uint8_t)127}) {
            const Run r = run(preset(p), kSeeds[1], bounds::kBars, m);
            CHECK(r.dropped == 0, "%s Mischief %u: the host dropped %u", name(p), m, r.dropped);
            for (int ch = 0; ch < cap::kWorldChannels; ++ch)
                CHECK(groove::minSameChannelGap(r.hits, ch) >= (int)kMinHitGap, "%s ch %d gap %d", name(p), ch, groove::minSameChannelGap(r.hits, ch));
            for (const groove::Hit& h : r.hits) CHECK(h.vel >= 1 && h.vel <= 127 && h.value <= 127 && h.rank < cap::kRanks, "%s: vel %u rank %u", name(p), h.vel, h.rank);
        }
    CHECK(cn::kDesc.stateBytes <= cap::kWorldBytes && cn::kDesc.channels <= cap::kWorldChannels, "caps");
    // every channel of the default sky sounds over a cycle at full LIMIT
    uint8_t k[kKnobs];
    memcpy(k, preset(cn::kZodiac), kKnobs);
    k[cn::kLimit] = 127;
    const Run r = run(k, 1, 4);
    uint32_t heard = 0;
    for (const groove::Hit& h : r.hits) heard |= 1u << h.channel;
    CHECK(heard == (1u << cap::kWorldChannels) - 1, "strips heard over a cycle at full LIMIT: %02x", heard);
}

// Energy: rank is brightness alone, brighter never after fainter, and rank 0 sounds in every cycle.
static void testEnergy() {
    for (uint8_t limit : {(uint8_t)0, (uint8_t)40, (uint8_t)70, (uint8_t)127})
        for (uint8_t a = 10; a < 140; a += 5)
            for (uint8_t b = a; b < 140; b += 5)
                CHECK(cn::rankOf(a, cn::limitMag(limit)) <= cn::rankOf(b, cn::limitMag(limit)), "rank of mag %u above mag %u", a, b);
    for (int p = 0; p < cn::kPresets; ++p) {
        const Tick len = (Tick)cn::cycleSteps(preset(p)) * cap::kTicksPerStep;
        const Run r = run(preset(p), 1, bounds::kBars);
        std::set<Tick> withZero;
        int ranks[cap::kRanks] = {};
        for (const groove::Hit& h : r.hits) {
            ++ranks[h.rank];
            if (h.rank == 0) withZero.insert(h.tick / len);
        }
        for (Tick c = 0; c < (Tick)bounds::kBars * kTicksPerBar / len; ++c) CHECK(withZero.count(c) > 0, "%s: cycle %u has no rank-0 star", name(p), c);
        printf("  %s ranks: %d %d %d %d\n", name(p), ranks[0], ranks[1], ranks[2], ranks[3]);
    }
}

static std::set<uint32_t> stepChannels(const Hits& h) {
    std::set<uint32_t> o;
    for (const groove::Hit& x : h) o.insert(x.tick / cap::kTicksPerStep << 4 | x.channel);
    return o;
}

static void testTilt() {
    uint8_t a[kKnobs], b[kKnobs];
    memcpy(a, preset(cn::kZodiac), kKnobs);
    memcpy(b, a, kKnobs);
    b[cn::kTilt] = (uint8_t)(a[cn::kTilt] + 42);
    const std::set<uint32_t> x = stepChannels(run(a, 1, bounds::kBars).hits), y = stepChannels(run(b, 1, bounds::kBars).hits);
    int same = 0;
    for (uint32_t v : x) same += (int)y.count(v);
    const int changed = 100 - same * 100 / (int)std::max(x.size(), y.size());
    CHECK(changed >= bounds::kTiltChangesPctMin, "TILT +42 changed only %d%% of the hits", changed);
    printf("  TILT +42 changes %d%% of the (step, strip) hits\n", changed);
}

// Mischief: shooting stars fire; the stars' own hits are all still there.
static void testMischief() {
    for (int p = 0; p < cn::kPresets; ++p) {
        const Run a = run(preset(p), kSeeds[0], bounds::kBars), b = run(preset(p), kSeeds[0], bounds::kBars, 127);
        CHECK(b.mischiefTicks > 0, "%s: Mischief 127 never threw a shooting star", name(p));
        CHECK(a.mischiefTicks == 0, "%s: Mischief 0 fired", name(p));
        std::multiset<std::string> withM;
        for (const groove::Hit& h : b.hits) withM.insert(key(h, 1u << 30));
        int missing = 0;
        for (const groove::Hit& h : a.hits) missing += withM.count(key(h, 1u << 30)) == 0;
        CHECK(missing == 0, "%s: Mischief took %d star hits away", name(p), missing);
    }
}

// TENSION read at a sector's start follows the next sector's hits.
static void testTension() {
    uint8_t k[kKnobs];
    memcpy(k, preset(cn::kLodges), kKnobs);
    const int sps = cn::stepsPerSector(k[cn::kSpeed]), sectors = cn::cycleSteps(k) / sps;
    const Run r = run(k, 1, 8);
    std::vector<double> x, y;
    for (int sec = 0; sec + 1 < (int)r.tension.size() / sps && sec < sectors - 1; ++sec) {
        x.push_back(r.tension[sec * sps]);
        int n = 0;
        for (const groove::Hit& h : r.hits) n += (int)(h.tick / cap::kTicksPerStep) / sps == sec + 1;
        y.push_back(n);
    }
    double mx = 0, my = 0;
    for (size_t i = 0; i < x.size(); ++i) { mx += x[i]; my += y[i]; }
    mx /= x.size(); my /= y.size();
    double sxy = 0, sxx = 0, syy = 0;
    for (size_t i = 0; i < x.size(); ++i) { sxy += (x[i] - mx) * (y[i] - my); sxx += (x[i] - mx) * (x[i] - mx); syy += (y[i] - my) * (y[i] - my); }
    const int corr = sxx > 0 && syy > 0 ? (int)(100 * sxy / __builtin_sqrt(sxx * syy)) : 0;
    CHECK(corr >= bounds::kTensionCorrPctMin, "TENSION follows the next sector at only %d%%", corr);
    printf("  TENSION vs the next sector's hits: r = %d%%\n", corr);
}

// A SPEED turn keeps the line's place in the cycle, as a share of it.
static void testTurnKeepsPlace() {
    uint8_t k[kKnobs];
    memcpy(k, preset(cn::kZodiac), kKnobs);   // a beat a sector: 48 steps
    Slot s;
    start(s, &cn::kDesc, 1, k);
    TimedHit h[64];
    const Tick half = 24 * cap::kTicksPerStep;   // half the cycle
    for (Tick t = 0; t < half; ++t) worlds::tick(s, t, h, 64);
    const uint16_t before = s.readings[1];
    s.knobs[cn::kSpeed] = 127;   // a 16th a sector: 12 steps
    worlds::tick(s, half, h, 64);
    CHECK(stateOf(s).at == 6 && abs((int)s.readings[1] - (int)before) < 656, "SPEED turn moved the line: step %u, phase %u -> %u", stateOf(s).at, before, s.readings[1]);
}

static void testCycleLoops() {
    for (int p = 0; p < cn::kPresets; ++p)
        for (uint8_t cyc : {(uint8_t)1, (uint8_t)2}) {
            const Run r = run(preset(p), kSeeds[0], 8, 0, cyc);
            const Tick len = (Tick)cyc * kTicksPerBar;
            std::vector<std::string> per(8 / cyc);
            for (const groove::Hit& h : r.hits) per[h.tick / len] += key(h, len);
            for (size_t i = 1; i < per.size(); ++i) CHECK(per[i] == per[0], "%s CYCLE %d: loop %zu differs", name(p), cyc, i);
        }
    const Run m = run(preset(cn::kZodiac), kSeeds[0], 16, 127, 2);
    std::string a, b;
    for (const groove::Hit& h : m.hits) (h.tick / (2 * kTicksPerBar) % 2 ? b : a) += key(h, 2 * kTicksPerBar);
    CHECK(a != b, "Mischief 127 with CYCLE 2: loops identical");
}

// The demo deputy's additions (kernel-bounds.md, 2026-12-21).
static void testDeputyAdditions() {
    // Velocity monotone in brightness.
    for (int a = 0; a < 255; ++a) CHECK(cn::velOf((uint8_t)a) >= cn::velOf((uint8_t)(a + 1)), "velocity rises from mag %d to %d", a, a + 1);
    int moved[cap::kReadings] = {};
    for (int p = 0; p < cn::kPresets; ++p) {
        const Run r = run(preset(p), kSeeds[0], bounds::kBars);
        // Energy subset, exact.
        for (int k = 0; k + 1 < cap::kRanks; ++k) {
            std::set<std::string> lo, hi;
            for (const groove::Hit& h : r.hits) {
                const std::string key = std::to_string(h.tick) + "." + std::to_string(h.channel);
                if (h.rank <= k) lo.insert(key);
                if (h.rank <= k + 1) hi.insert(key);
            }
            for (const std::string& x : lo) CHECK(hi.count(x) > 0, "%s: rank <= %d hit %s missing at rank <= %d", name(p), k, x.c_str(), k + 1);
        }
        // Rank 0 at least once every 2 bars (the windows wrap nothing: the run starts on a bar line).
        Tick last = 0;
        int worst = 0;
        for (const groove::Hit& h : r.hits)
            if (h.rank == 0) { worst = std::max(worst, (int)(h.tick - last)); last = h.tick; }
        worst = std::max(worst, (int)((Tick)bounds::kBars * kTicksPerBar - last));
        CHECK(worst <= bounds::kRankZeroGapBarsMax * (int)kTicksPerBar, "%s: rank 0 silent for %d ticks", name(p), worst);
        // Readings move over one cycle or 8 bars, the shorter.
        Slot s;
        start(s, &cn::kDesc, 1, preset(p));
        TimedHit h[64];
        const Tick span = std::min<Tick>((Tick)cn::cycleSteps(preset(p)) * cap::kTicksPerStep, bounds::kReadingBarsMax * kTicksPerBar);
        uint16_t lo[cap::kReadings], hi[cap::kReadings];
        for (int i = 0; i < cap::kReadings; ++i) { lo[i] = 65535; hi[i] = 0; }
        for (Tick t = 0; t < span; ++t) {
            worlds::tick(s, t, h, 64);
            for (int i = 0; i < cap::kReadings; ++i) { lo[i] = std::min(lo[i], s.readings[i]); hi[i] = std::max(hi[i], s.readings[i]); }
        }
        for (int i = 0; i < cap::kReadings; ++i) {
            const int pct = (hi[i] - lo[i]) * 100 / 65535;
            moved[i] = std::max(moved[i], pct);
        }
        printf("  %s readings move: TENSION %d%%, PHASE %d%%, SPREAD %d%%\n", name(p), (hi[0] - lo[0]) * 100 / 65535, (hi[1] - lo[1]) * 100 / 65535,
               (hi[2] - lo[2]) * 100 / 65535);
        // A shooting star: at most one a bar, through all eight channels in order, quieter than any star.
        const Run m = run(preset(p), kSeeds[0], bounds::kBars + 1, 127);   // (a bar more: the last star falls to its end)
        std::multiset<std::string> plain;
        for (const groove::Hit& x : run(preset(p), kSeeds[0], bounds::kBars + 1).hits) plain.insert(key(x, 1u << 30));
        std::vector<groove::Hit> fall;
        int quietest = 127;
        for (const groove::Hit& x : m.hits) {
            auto it = plain.find(key(x, 1u << 30));
            if (it == plain.end()) { fall.push_back(x); continue; }
            plain.erase(it);
            quietest = std::min(quietest, (int)x.vel);
        }
        std::map<int, int> thrown;
        for (size_t i = 0; i < fall.size(); ++i) {
            const groove::Hit& x = fall[i];
            const int ch = (int)(i % cap::kWorldChannels);
            thrown[(int)(x.tick / kTicksPerBar)] += ch == 0;
            CHECK(x.channel == ch && x.rank == bounds::kMeteorRank && x.vel < quietest, "%s: a star's hit %d is on channel %d, rank %d, velocity %d of %d",
                  name(p), ch, x.channel, x.rank, x.vel, quietest);
            CHECK(!ch || x.tick >= fall[i - 1].tick + kMinHitGap, "%s: a star's hits %d ticks apart", name(p), (int)(x.tick - fall[i - 1].tick));
        }
        for (auto& b : thrown) CHECK(b.second <= bounds::kMeteorsPerBarMax, "%s bar %d: %d shooting stars", name(p), b.first, b.second);
        CHECK(fall.size() >= cap::kWorldChannels, "%s: Mischief 127 threw no shooting star in %d bars", name(p), bounds::kBars);
    }
    static const char* kNames[] = {"TENSION", "PHASE", "SPREAD"};
    for (int i = 0; i < cap::kReadings; ++i) CHECK(moved[i] >= bounds::kReadingMovePctMin, "%s moves only %d%% in every preset", kNames[i], moved[i]);
}

static void testRegistry() {
    CHECK(find(core::unit::Constellation) == &cn::kDesc, "registry row");
    const core::UnitId kCommitted[] = {core::unit::Transport, core::unit::Fireflies, core::unit::Aftershock, core::unit::Sandpile, core::unit::Constellation};
    for (core::UnitId id : kCommitted) CHECK(find(id) != nullptr, "committed world id %u missing", id);
    CHECK(cn::skies() == 3 && cn::skyRow(0).sectors == 12 && cn::skyRow(1).sectors == 28 && cn::skyRow(2).sectors == 27, "the skies' cycles");
}

static int litPixels(const gfx::Canvas& c, WorldRect a) {
    static uint16_t strip[gfx::kWidth * 16];
    int lit = 0;
    for (int y0 = a.y; y0 < a.y + a.h; y0 += 16) {
        c.raster(strip, y0, 16);
        for (int i = 0; i < gfx::kWidth * 16; ++i) lit += strip[i] != 0;
    }
    return lit;
}

static void testFaces() {
    alignas(8) static uint8_t arena[65536];
    gfx::Canvas c(arena, sizeof arena);
    uint8_t k[kKnobs];
    memcpy(k, preset(cn::kZodiac), kKnobs);
    k[cn::kLimit] = 127;   // the most stars there are to draw
    Slot s;
    start(s, &cn::kDesc, 3, k);
    s.mischief = 127;
    TimedHit h[64];
    for (Tick t = 0; t < 5 * kTicksPerBar + 30; ++t) worlds::tick(s, t, h, 64);
    size_t worstDraw = 0, worstFace = 0;
    for (int garble = 0; garble < 2; ++garble) {
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (garble) memset(copy, 0xFF, sizeof copy);   // every field at its worst
        const WorldRect cell{300, 100, 180, 120};
        c.begin(0);
        cn::kDesc.draw(copy, c, cell, 0x5888E0);
        CHECK(!c.overflowed(), "small face overflowed");
        worstDraw = std::max(worstDraw, c.used());
        CHECK(garble || litPixels(c, cell) > 0, "the small face drew nothing");
        FaceIn in{};
        in.st = copy;
        in.knobs = k;
        in.cycle = garble ? 0xFFFF : 0x4000;
        in.channel = garble ? 200 : 2;
        c.begin(0);
        cn::kDesc.face(in, c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
        CHECK(!c.overflowed(), "scene overflowed the arena");
        worstFace = std::max(worstFace, c.used());
        CHECK(litPixels(c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight}) > 0, "the scene drew nothing");
    }
    printf("  faces: small %zu B, scene %zu B of commands a frame (LIMIT full)\n", worstDraw, worstFace);
}

static uint64_t hashOf(const Hits& hs) {   // FNV-1a over every hit of a run
    uint64_t x = 1469598103934665603ull;
    auto mix = [&](uint32_t v) { for (int i = 0; i < 4; ++i) { x ^= (v >> (8 * i)) & 255; x *= 1099511628211ull; } };
    for (const groove::Hit& h : hs) { mix(h.tick); mix((uint32_t)h.channel << 24 | h.vel << 16 | h.value << 8 | h.rank); }
    return x;
}

static void testGoldens(const char* path) {
    std::string now;
    for (int p = 0; p < cn::kPresets; ++p)
        for (uint8_t mischief : {(uint8_t)0, (uint8_t)48})
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, kGoldenBars, mischief);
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

static void costPerTick() {   // the densest sky: Long Night's zodiac at full LIMIT, a 16th a sector, Mischief on
    uint8_t k[kKnobs];
    memcpy(k, preset(cn::kZodiac), kKnobs);
    k[cn::kLimit] = 127;
    Slot s;
    start(s, &cn::kDesc, 7, k);
    s.mischief = 64;
    TimedHit h[64];
    constexpr int kTicks = 64 * kTicksPerBar;
    long long total = 0, worst = 0;
    for (Tick t = 0; t < kTicks; ++t) {
        const auto a = std::chrono::steady_clock::now();
        worlds::tick(s, t, h, 64);
        const long long ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count();
        total += ns;
        worst = std::max(worst, ns);
    }
    printf("  cost: Constellation (Zodiac, LIMIT 127) host %lld ns/tick mean, worst %lld ns, over %d ticks; state %u B\n", total / kTicks, worst, kTicks,
           cn::kDesc.stateBytes);
}

int main() {
    std::string golden = __FILE__;
    golden = golden.substr(0, golden.find_last_of('/') + 1) + "golden/constellation_hits.golden";
    testBounds();
    testContract();
    testEnergy();
    testTilt();
    testMischief();
    testTension();
    testTurnKeepsPlace();
    testCycleLoops();
    testDeputyAdditions();
    testRegistry();
    testFaces();
    testGoldens(golden.c_str());
    costPerTick();
    printf(g_fail ? "constellation: %d FAILED\n" : "constellation: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
