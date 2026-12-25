// Fireflies (S08): groove proxies inside the demo deputy's bounds (FirefliesBounds.h), hit goldens for
// every preset x 3 seeds x 16 bars, exact CYCLE loops at Mischief 0, the Energy subset rule, the
// registry, world zero, and the host cost per tick. The same binary runs under WASM (node) and must
// match the same golden file: that is the host/WASM parity check for worlds.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "FirefliesBounds.h"
#include "GrooveProxy.h"
#include "gfx/Canvas.h"
#include "worlds/Fireflies.h"
#include "worlds/Registry.h"
#include "worlds/Transport.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace worlds;
using groove::Hits;
using core::kNoUnit;
constexpr uint32_t kSeeds[bounds::kSeeds] = {1, 0xC0FFEE, 20261219};

struct Run {
    Hits hits;
    std::vector<uint16_t> tension, spread;   // per tick
    int mischiefTicks = 0;
};

// Runs a preset for `bars`, optionally switching to `then` knobs on bar `switchBar`.
static Run run(const uint8_t* knobs, uint32_t seed, int bars, uint8_t mischief = 0, uint8_t cycle = 0,
               const uint8_t* then = nullptr, int switchBar = -1) {
    Run r;
    worlds::Slot s;
    worlds::start(s, &fireflies::kDesc, seed, knobs);
    s.mischief = mischief;
    worlds::setCycle(s, cycle);
    worlds::TimedHit h[64];
    for (Tick t = 0; t < (Tick)bars * kTicksPerBar; ++t) {
        if (then && t == (Tick)switchBar * kTicksPerBar) memcpy(s.knobs, then, kKnobs);
        const int n = worlds::tick(s, t, h, 64);
        for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        r.tension.push_back(s.readings[0]);
        r.spread.push_back(s.readings[2]);
        r.mischiefTicks += s.mischiefFired;
    }
    return r;
}

static int pctOfFull(const std::vector<uint16_t>& v, int b0, int b1) {   // mean over bars [b0, b1), % of full scale
    uint64_t sum = 0;
    for (int t = b0 * (int)kTicksPerBar; t < b1 * (int)kTicksPerBar; ++t) sum += v[t];
    return (int)(sum * 100 / ((uint64_t)(b1 - b0) * kTicksPerBar * 65535));
}

static const uint8_t* preset(int p) { return fireflies::kPreset[p].knobs; }

static void testScattered() {
    for (uint32_t seed : kSeeds) {
        const Run r = run(preset(fireflies::kScattered), seed, bounds::kBars);
        const int a = groove::alignedPct(r.hits, bounds::kMeasureFrom, bounds::kBars);
        CHECK(a <= bounds::kScatteredAlignedMax, "Scattered seed %u aligned %d%%", seed, a);
        for (int ch = 0; ch < bounds::kCount; ++ch) {
            for (int b = 0; b < bounds::kBars; ++b) {
                const int n = groove::hitsIn(r.hits, b, ch);
                CHECK(n >= bounds::kScatteredHitsMin && n <= bounds::kScatteredHitsMax, "Scattered seed %u ch %d bar %d: %d hits", seed, ch, b, n);
            }
            CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kScatteredMinGap, "Scattered seed %u ch %d gap %d", seed, ch, groove::minSameChannelGap(r.hits, ch));
        }
        const int sp = pctOfFull(r.spread, bounds::kMeasureFrom, bounds::kBars);
        CHECK(sp >= bounds::kScatteredSpreadMin, "Scattered seed %u spread %d%%", seed, sp);
        printf("  Scattered seed %-9u aligned %3d%%  spread %3d%%  tension %3d%%\n", seed, a, sp, pctOfFull(r.tension, bounds::kMeasureFrom, bounds::kBars));
    }
}

static void testFlams() {
    for (uint32_t seed : kSeeds) {
        const Run r = run(preset(fireflies::kFlams), seed, bounds::kBars);
        const int a = groove::alignedPct(r.hits, bounds::kMeasureFrom, bounds::kBars);
        CHECK(a >= bounds::kFlamsAlignedMin && a <= bounds::kFlamsAlignedMax, "Flams seed %u aligned %d%%", seed, a);
        for (int ch = 0; ch < bounds::kCount; ++ch)
            for (int b = bounds::kMeasureFrom; b < bounds::kBars; ++b) {
                const int n = groove::hitsIn(r.hits, b, ch);
                CHECK(n >= bounds::kFlamsHitsMin && n <= bounds::kFlamsHitsMax, "Flams seed %u ch %d bar %d: %d hits", seed, ch, b, n);
            }
        const int f = groove::flamBeatPct(r.hits, bounds::kMeasureFrom, bounds::kBars);
        CHECK(f >= bounds::kFlamsBeatPctMin, "Flams seed %u flam beats %d%%", seed, f);
        printf("  Flams     seed %-9u aligned %3d%%  flam beats %3d%%\n", seed, a, f);
    }
}

static void testLocked() {
    for (uint32_t seed : kSeeds) {
        const Run r = run(preset(fireflies::kLocked), seed, bounds::kLockedDriftBars);
        const int a = groove::alignedPct(r.hits, bounds::kMeasureFrom, bounds::kBars);
        CHECK(a >= bounds::kLockedAlignedMin, "Locked seed %u aligned %d%%", seed, a);
        for (int b = bounds::kMeasureFrom; b < bounds::kBars; ++b) {
            for (int ch = 0; ch < bounds::kCount; ++ch)
                CHECK(groove::hitsIn(r.hits, b, ch) == bounds::kLockedHitsPerChannel, "Locked seed %u ch %d bar %d: %d hits", seed, ch, b, groove::hitsIn(r.hits, b, ch));
            CHECK(groove::barsEqual(r.hits, b, b + 1), "Locked seed %u: bar %d != bar %d", seed, b, b + 1);
        }
        const int sp = pctOfFull(r.spread, bounds::kMeasureFrom, bounds::kBars), te = pctOfFull(r.tension, bounds::kMeasureFrom, bounds::kBars);
        CHECK(sp <= bounds::kLockedSpreadMax, "Locked seed %u spread %d%%", seed, sp);
        CHECK(te <= bounds::kLockedTensionMax, "Locked seed %u tension %d%%", seed, te);
        // The clock term: the last 8 of 64 bars are as aligned as bars 9 to 16.
        const int late = groove::alignedPct(r.hits, bounds::kLockedDriftBars - 8, bounds::kLockedDriftBars);
        CHECK(late >= a, "Locked seed %u drifts: %d%% -> %d%%", seed, a, late);
        printf("  Locked    seed %-9u aligned %3d%% (bars 57-64 %3d%%)  spread %3d%%  tension %3d%%\n", seed, a, late, sp, te);
    }
}

static void testPendulum() {
    const uint8_t* k = preset(fireflies::kPendulum);
    const int bars = fireflies::ladderBars(k[fireflies::kDetune]);
    CHECK(bars > 0, "Pendulum is not a ladder");
    for (uint32_t seed : kSeeds) {
        const Run r = run(k, seed, bounds::kBars);
        for (int cyc = 0; cyc < bounds::kBars / bars; ++cyc) {
            for (int ch = 0; ch < bounds::kCount; ++ch) {
                int n = 0;
                bool atZero = false;
                for (const groove::Hit& h : r.hits) {
                    if (h.channel != ch || (int)(h.tick / kTicksPerBar) / bars != cyc) continue;
                    ++n;
                    atZero |= h.tick == (Tick)cyc * bars * kTicksPerBar;
                }
                CHECK(n == fireflies::ladderFlashes(k, ch), "Pendulum seed %u cycle %d ch %d: %d flashes, want %d", seed, cyc, ch, n, fireflies::ladderFlashes(k, ch));
                CHECK(atZero, "Pendulum seed %u cycle %d ch %d: no flash at tick 0 of the cycle", seed, cyc, ch);
            }
        }
    }
    printf("  Pendulum  %d-bar ladder, flashes per cycle %d..%d\n", bars, fireflies::ladderFlashes(k, 0), fireflies::ladderFlashes(k, bounds::kCount - 1));
}

static void testConvergence() {
    constexpr int kFrom = 8;   // a bar line, after Scattered has settled
    const uint8_t* lockedK = preset(fireflies::kLocked);
    for (uint32_t seed : kSeeds) {
        // A jump: locked within 2 bars, with Tension up while it pulls.
        const Run j = run(preset(fireflies::kScattered), seed, kFrom + bounds::kJumpLockBars + 1, 0, 0, lockedK, kFrom);
        const int locked = groove::alignedPct(j.hits, kFrom + bounds::kJumpLockBars - 1, kFrom + bounds::kJumpLockBars);
        CHECK(locked >= bounds::kConvergeAlignedMin, "Jump seed %u: bar %d aligned %d%%", seed, bounds::kJumpLockBars, locked);
        // "While converging" is the bar after the jump. A swarm that happens to sit near the beat has less
        // to do, so its mean is low; the bound is on the peak inside that bar.
        int peak = 0;
        for (Tick t = kFrom * kTicksPerBar; t < (kFrom + 1) * kTicksPerBar; ++t)
            if ((int)(j.tension[t] * 100u / 65535) > peak) peak = (int)(j.tension[t] * 100u / 65535);
        CHECK(peak >= bounds::kConvergeTensionMin, "Jump seed %u: tension peaked at %d%% while converging", seed, peak);

        // A linear ramp of K from 0 to Locked's over 8 bars, one knob value per step, as a card would turn it.
        Run r;
        Slot s;
        start(s, &fireflies::kDesc, seed, preset(fireflies::kScattered));
        TimedHit h[64];
        const int rampSteps = bounds::kConvergeBars * 16;
        for (Tick t = 0; t < (Tick)(kFrom + bounds::kConvergeBars) * kTicksPerBar; ++t) {
            if (t >= kFrom * kTicksPerBar && t % cap::kTicksPerStep == 0) {
                const int step = (int)(t / cap::kTicksPerStep) - kFrom * 16 + 1;
                // K is linear in time; the knob is square-law (K = knob^2 / 40960 of the rate), so the knob follows a square root.
                const int st = step > rampSteps ? rampSteps : step, top = lockedK[fireflies::kCoupling];
                int knob = 0;
                while ((knob + 1) * (knob + 1) * rampSteps <= top * top * st) ++knob;
                s.knobs[fireflies::kCoupling] = (uint8_t)knob;
            }
            const int n = worlds::tick(s, t, h, 64);
            for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        }
        const int reached = groove::alignedPct(r.hits, kFrom + bounds::kConvergeBars - 1, kFrom + bounds::kConvergeBars);
        CHECK(reached >= bounds::kConvergeAlignedMin, "Ramp seed %u: bar %d aligned %d%%", seed, bounds::kConvergeBars, reached);
        int best = -1, dip = 0;
        printf("  Converge  seed %-9u jump: bar 2 %3d%%, tension peak %d%%; ramp 2-bar avg:", seed, locked, peak);
        for (int b = kFrom; b + 2 <= kFrom + bounds::kConvergeBars; ++b) {
            const int a = groove::alignedPct(r.hits, b, b + 2);
            printf(" %d", a);
            if (a > best) best = a;
            if (best - a > dip) dip = best - a;
        }
        printf(" (bar 8: %d%%)\n", reached);
        CHECK(dip <= bounds::kConvergeMaxDip, "Ramp seed %u: 2-bar average dipped %d points", seed, dip);
    }
}

static void testSilence() {
    for (int p = 0; p < fireflies::kPresets; ++p)
        for (uint32_t seed : kSeeds)
            for (uint8_t cnt : {(uint8_t)48, (uint8_t)127}) {   // COUNT 4 and 8
                uint8_t k[kKnobs];
                memcpy(k, preset(p), sizeof(k));
                k[fireflies::kCount] = cnt;
                const Run r = run(k, seed, bounds::kBars);
                const int g = groove::longestSilence(r.hits, kTicksPerBar, bounds::kBars * kTicksPerBar);
                CHECK(g <= bounds::kLongestSilenceMax, "%s seed %u count %d: silence %d ticks", fireflies::kPreset[p].name, seed, fireflies::count(cnt), g);
            }
}

static void testCycleLoops() {
    for (int p = 0; p < fireflies::kPresets; ++p)
        for (uint8_t cyc : {(uint8_t)1, (uint8_t)2, (uint8_t)4})
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, bounds::kBars, 0, cyc);
                const int len = cyc * kTicksPerBar;
                std::vector<std::string> per(bounds::kBars / cyc);
                for (const groove::Hit& h : r.hits) {
                    char b[32];
                    snprintf(b, sizeof b, "%u.%u.%u.%u.%u;", h.tick % len, h.channel, h.vel, h.value, h.rank);
                    per[h.tick / len] += b;
                }
                for (size_t i = 1; i < per.size(); ++i)
                    CHECK(per[i] == per[0], "%s seed %u CYCLE %d: cycle %zu differs", fireflies::kPreset[p].name, seed, cyc, i);
            }
    // Mischief is the only thing that varies a loop.
    const Run m = run(preset(fireflies::kLocked), kSeeds[0], bounds::kBars, 64, 4);
    CHECK(m.mischiefTicks > 0, "Mischief 64 never fired");
    std::string a, b;
    for (const groove::Hit& h : m.hits) (h.tick < 4 * kTicksPerBar ? a : (h.tick < 8 * kTicksPerBar ? b : a)) += std::to_string(h.tick % (4 * kTicksPerBar)) + ",";
    CHECK(a != b, "Mischief 64 with CYCLE 4: cycles identical");
}

static void testEnergySubset() {
    for (int p = 0; p < fireflies::kPresets; ++p) {
        const Run r = run(preset(p), kSeeds[1], bounds::kBars);
        int ranks[cap::kRanks] = {};
        for (const groove::Hit& h : r.hits) ranks[h.rank < cap::kRanks ? h.rank : cap::kRanks - 1]++;
        for (int e = 0; e + 1 < cap::kRanks; ++e)
            for (const groove::Hit& h : r.hits)
                if (worlds::sounds(h.rank, (uint8_t)e)) CHECK(worlds::sounds(h.rank, (uint8_t)(e + 1)), "Energy %d hit missing at %d", e, e + 1);
        for (int k = 0; k < cap::kRanks; ++k) CHECK(ranks[k] > 0, "%s: no hits of rank %d", fireflies::kPreset[p].name, k);
        for (const groove::Hit& h : r.hits) CHECK(h.rank == h.channel * cap::kRanks / bounds::kCount, "rank is not the firefly index");
    }
}

static void testRegistryAndTransport() {
    std::vector<UnitId> ids;
    for (int i = 0; i < worlds::count(); ++i) {
        const WorldDesc* d = worlds::at(i);
        CHECK(d->id != kNoUnit, "%s has id 0", d->name);
        for (UnitId x : ids) CHECK(x != d->id, "duplicate world id %u", d->id);
        ids.push_back(d->id);
        CHECK(d->stateBytes <= cap::kWorldBytes, "%s state %u B over the cap", d->name, d->stateBytes);
        CHECK(d->channels <= cap::kWorldChannels, "%s channels", d->name);
        CHECK(worlds::find(d->id) == d, "find(%u)", d->id);
    }
    CHECK(worlds::find(kNoUnit) == nullptr && worlds::find(999) == nullptr, "unknown ids must be null");
    // The committed id list: append-only. A new world adds a line; no line ever changes.
    const UnitId kCommitted[] = {core::unit::Transport, core::unit::Fireflies};
    for (UnitId id : kCommitted) CHECK(worlds::find(id) != nullptr, "committed world id %u missing", id);

    worlds::Slot s;
    const uint8_t energy[kKnobs] = {127, 0, 0, 0};
    worlds::start(s, &transport::kDesc, 0, energy);
    worlds::TimedHit h[8];
    int hits = 0;
    for (Tick t = 0; t < 2 * kTicksPerBar; ++t) {
        hits += worlds::tick(s, t, h, 8);
        if (t % kTicksPerBar == 0) CHECK(s.readings[0] == 0 && s.readings[1] == 65535, "transport at the bar line: %u %u", s.readings[0], s.readings[1]);
        if (t % kTicksPerBar == kTicksPerBar / 2) CHECK(s.readings[0] == 32768, "transport half bar %u", s.readings[0]);
        CHECK(s.readings[2] == 65535, "transport energy");
    }
    CHECK(hits == 0, "the transport proposes no hits");
}

static void testHostHelpers() {
    CHECK(worlds::quantize(30, 100, 24) == 24 && worlds::quantize(30, 0, 24) == 30 && worlds::quantize(30, 50, 24) == 27, "quantize");
    CHECK(worlds::quantize(20, 100, 24) == 24 && worlds::quantize(20, 50, 24) == 22, "quantize up");
    worlds::TimedHit h[] = {{5, 1, 40, 0, 0}, {5, 0, 90, 0, 0}, {5, 1, 100, 0, 0}, {3, 1, 20, 0, 0}};
    const int n = worlds::merge(h, 4);
    CHECK(n == 3 && h[0].tick == 3 && h[1].channel == 0 && h[2].vel == 100, "merge");
}

// The host holds every world to cap::kHitsPerChannelPerStep, dropping the highest rank numbers first.
namespace flood {
struct St { uint8_t unused; };
void reset(void*, uint32_t, const uint8_t*) {}
void tick(void*, const WorldIn&, WorldOut& o) {   // three hits on channel 0 every tick, ranks 3, 1, 2; one on a channel it lacks
    const uint8_t ranks[] = {3, 1, 2};
    for (uint8_t r : ranks) if (o.n < o.cap) o.hits[o.n++] = WorldHit{0, 100, 64, r};
    if (o.n < o.cap) o.hits[o.n++] = WorldHit{5, 100, 64, 0};
}
const WorldDesc kDesc = {999, "Flood", {{"A", 0}, {"B", 0}, {"C", 0}, {"D", 0}}, 1, {"CH"}, {}, sizeof(St), reset, tick, nullptr};
}   // namespace flood

static void testHitCap() {
    Slot s;
    const uint8_t k[kKnobs] = {};
    start(s, &flood::kDesc, 0, k);
    TimedHit h[16];
    int perStep = 0, ranksOk = 1;
    for (Tick t = 0; t < 4 * cap::kTicksPerStep; ++t) {
        const int n = worlds::tick(s, t, h, 16);
        for (int i = 0; i < n; ++i) ranksOk &= h[i].tick == t;
        if (t % cap::kTicksPerStep == 0) {
            perStep = n;
            CHECK(n == 3 && h[0].rank == 1 && h[1].rank == 2 && h[2].rank == 3, "first tick of a step: %d hits", n);
        } else {
            perStep += n;
            if (t % cap::kTicksPerStep == 1) CHECK(n == 1 && h[0].rank == 1, "second tick: %d hits, rank %d (want the lowest rank kept)", n, n ? h[0].rank : -1);
        }
        if (t % cap::kTicksPerStep == cap::kTicksPerStep - 1) CHECK(perStep == cap::kHitsPerChannelPerStep, "step passed %d hits", perStep);
    }
    CHECK(ranksOk, "the host stamps each hit with the tick it was proposed on");
    CHECK(s.dropped > 0, "drops are counted");
}

// The face draws from a copy and clamps what it indexes with: a garbled copy draws nothing out of range.
static void testFace() {
    alignas(8) static uint8_t arena[49152];
    static uint16_t strip[gfx::kWidth * 16];
    gfx::Canvas c(arena, sizeof arena);
    Slot s;
    start(s, &fireflies::kDesc, 3, preset(fireflies::kFlams));
    TimedHit h[64];
    for (Tick t = 0; t < kTicksPerBar; ++t) worlds::tick(s, t, h, 64);
    int lit = 0;
    for (int garble = 0; garble < 2; ++garble) {
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (garble) reinterpret_cast<fireflies::State*>(copy)->n = 200;
        c.begin(0);
        FaceIn in{};
        in.st = copy;
        in.knobs = s.knobs;
        in.channel = garble ? 200 : 2;
        fireflies::kDesc.face(in, c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
        CHECK(!c.overflowed(), "face overflowed the arena");
        for (int y0 = 0; y0 + 16 <= gfx::kHeight; y0 += 16) {
            c.raster(strip, y0, 16);
            for (int i = 0; i < gfx::kWidth * 16; ++i) lit += strip[i] != 0;
        }
    }
    CHECK(lit > 0, "the face drew nothing");
    printf("  face: %zu B of commands per frame\n", c.used());
}

// FNV-1a over every hit of a run.
static uint64_t hashOf(const Hits& hs) {
    uint64_t x = 1469598103934665603ull;
    auto mix = [&](uint32_t v) { for (int i = 0; i < 4; ++i) { x ^= (v >> (8 * i)) & 255; x *= 1099511628211ull; } };
    for (const groove::Hit& h : hs) { mix(h.tick); mix((uint32_t)h.channel << 24 | h.vel << 16 | h.value << 8 | h.rank); }
    return x;
}

// For the page: COUNT flies fireflies in and out, each in kArrive ticks, and the slot's copy says what rank each channel last sounded at (Energy's ghosts).
static void testArrivals() {
    Slot s;
    uint8_t k[kKnobs];
    memcpy(k, fireflies::kDesc.preset[0].knobs, kKnobs);
    k[fireflies::kCount] = 0;
    start(s, &fireflies::kDesc, 5, k);
    const auto& st = *reinterpret_cast<const fireflies::State*>(s.state);
    CHECK(st.here[0] == fireflies::kArrive && !st.here[7], "at PLAY the ones COUNT lets in are home");
    TimedHit h[64];
    Tick t = 0;
    int rank[cap::kWorldChannels];
    for (int& r : rank) r = -1;
    const auto run = [&](int ticks) { for (int i = 0; i < ticks; ++i, ++t) { const int n = worlds::tick(s, t, h, 64); for (int j = 0; j < n; ++j) rank[h[j].channel] = h[j].rank; } };
    s.knobs[fireflies::kCount] = 127;
    run(fireflies::kArrive / 2);
    CHECK(st.here[7] == fireflies::kArrive / 2, "half way in: %d", st.here[7]);
    run(fireflies::kArrive);
    CHECK(st.here[7] == fireflies::kArrive && !st.moving, "home: %d", st.here[7]);
    run(2 * kTicksPerBar);
    SlotView v;
    view(s, t, v);
    for (int ch = 0; ch < cap::kWorldChannels; ++ch) CHECK(rank[ch] >= 0 && v.rank[ch] == rank[ch], "channel %d last hit at rank %d, the copy says %d", ch, rank[ch], v.rank[ch]);
    s.knobs[fireflies::kCount] = 0;
    run(fireflies::kArrive + 1);
    CHECK(!st.here[7] && st.here[0] == fireflies::kArrive && !st.moving, "and gone: %d", st.here[7]);
}

static void testGoldens(const char* path) {
    std::string now;
    for (int p = 0; p < fireflies::kPresets; ++p)
        for (uint32_t seed : kSeeds) {
            const Run r = run(preset(p), seed, bounds::kBars);
            char line[128];
            snprintf(line, sizeof line, "%s %u %zu %016llx\n", fireflies::kPreset[p].name, seed, r.hits.size(), (unsigned long long)hashOf(r.hits));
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

static void costPerTick() {
    worlds::Slot s;
    worlds::start(s, &fireflies::kDesc, 7, preset(fireflies::kFlams));
    worlds::TimedHit h[64];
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
    printf("  cost: Fireflies (8 flies) host %lld ns/tick mean, p99 %lld ns, over %d ticks; state %u B\n", total / kTicks, ns[kTicks * 99 / 100], kTicks,
           fireflies::kDesc.stateBytes);
}

int main() {
    // next to this file, so the host and the WASM build (NODERAWFS) read the same golden
    std::string golden = __FILE__;
    golden = golden.substr(0, golden.find_last_of('/') + 1) + "golden/fireflies_hits.golden";
    testScattered();
    testFlams();
    testLocked();
    testPendulum();
    testConvergence();
    testSilence();
    testCycleLoops();
    testEnergySubset();
    testRegistryAndTransport();
    testHostHelpers();
    testHitCap();
    testFace();
    testArrivals();
    testGoldens(golden.c_str());
    costPerTick();
    printf(g_fail ? "worlds: %d FAILED\n" : "worlds: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
