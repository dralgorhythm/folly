// Sandpile (W04): the demo deputy's bounds (SandpileBounds.h) on the default preset over 3 seeds x 16 phrases,
// the contract rules (channel gap, velocity, Energy subset, CYCLE loops, Mischief never moves a grain in time),
// a 115-cell avalanche that still ends before the one, HOLD 0 interleaving, the face on a garbled copy, hit
// goldens (every preset x Mischief 0 and 48 x 3 seeds x 16 bars) and the host cost per tick, worst tick apart.
// The same binary runs under WASM (node) against the same golden file.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "GrooveProxy.h"
#include "SandpileBounds.h"
#include "gfx/Canvas.h"
#include "worlds/Registry.h"
#include "worlds/Sandpile.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace worlds;
using groove::Hits;
constexpr uint32_t kSeeds[bounds::kSeeds] = {1, 0xC0FFEE, 20261219};
constexpr Tick kPhrase = bounds::kHoldBars * kTicksPerBar;

static const uint8_t* preset(int p) { return sandpile::kPreset[p].knobs; }
static const char* name(int p) { return sandpile::kPreset[p].name; }
static const sandpile::State& stateOf(const Slot& s) { return *reinterpret_cast<const sandpile::State*>(s.state); }

struct Run {
    Hits hits;
    std::vector<uint16_t> tension;
    std::vector<int> release;   // cells toppled per phrase (HOLD runs)
    int mischiefTicks = 0;
    uint32_t dropped = 0;
};

using Poke = void (*)(sandpile::State&);
static Run run(const uint8_t* knobs, uint32_t seed, int bars, uint8_t mischief = 0, uint8_t cycle = 0, Poke poke = nullptr, bool shy = false) {
    Run r;
    Slot s;
    start(s, &sandpile::kDesc, seed, knobs);
    if (poke) poke(*reinterpret_cast<sandpile::State*>(s.state));
    s.mischief = mischief;
    s.shyMischief = shy;
    setCycle(s, cycle);
    TimedHit h[64];
    const int hold = sandpile::holdBars(knobs[sandpile::kHold]);
    for (Tick t = 0; t < (Tick)bars * kTicksPerBar; ++t) {
        const int n = worlds::tick(s, t, h, 64);
        for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        r.tension.push_back(s.readings[0]);
        r.mischiefTicks += s.mischiefFired;
        if (hold && (t + 1) % ((Tick)hold * kTicksPerBar) == 0) r.release.push_back(stateOf(s).toppled);
    }
    r.dropped = s.dropped;
    return r;
}

// The release hits of the phrase that ends at `end` (exclusive).
static Hits releaseOf(const Hits& hs, Tick end) {
    Hits o;
    for (const groove::Hit& h : hs)
        if (h.channel != sandpile::kGrain && h.tick < end && h.tick + kPhrase >= end) o.push_back(h);
    return o;
}

static int median(std::vector<int> v) {
    std::sort(v.begin(), v.end());
    return v.empty() ? 0 : v[v.size() / 2];
}

static std::string list(const std::vector<int>& v) {
    std::string s;
    for (int x : v) s += std::to_string(x) + " ";
    return s;
}

// Fills end on the one, and decay rather than cut; nothing between releases but the trickle.
static void testFillsEndOnTheOne() {
    for (uint32_t seed : kSeeds) {
        const Run r = run(preset(sandpile::kFill), seed, bounds::kBars);
        CHECK(r.dropped == 0, "seed %u: the host dropped %u", seed, r.dropped);
        for (const groove::Hit& h : r.hits) {
            if (h.channel == sandpile::kGrain) continue;
            const Tick pos = h.tick % kPhrase;
            CHECK(pos >= kPhrase - bounds::kReleaseWindowTicks, "seed %u: a wave at tick %u, outside its phrase's last beat", seed, h.tick);
        }
        int clippedChecked = 0;
        for (int ph = 1; ph <= bounds::kPhrases; ++ph) {
            const Hits rel = releaseOf(r.hits, (Tick)ph * kPhrase);
            if (rel.size() < 2) continue;
            int loud = 0;
            for (const groove::Hit& h : rel) loud = std::max(loud, (int)h.vel);
            CHECK(rel.back().vel * 100 <= loud * bounds::kLastOverLoudestPct, "seed %u phrase %d: last wave %u vs loudest %d (cut, not decayed)", seed, ph,
                  rel.back().vel, loud);
            ++clippedChecked;
        }
        CHECK(clippedChecked > 0, "seed %u: no release of two or more hits", seed);
    }
}

// A large avalanche (the whole square primed at 3, one grain dammed on the centre) still ends before the one.
static void testLargeAvalanche() {
    uint8_t k[kKnobs];
    memcpy(k, preset(sandpile::kFill), kKnobs);
    k[sandpile::kPour] = 0;
    const Run r = run(k, kSeeds[0], 2 * bounds::kHoldBars, 0, 0, [](sandpile::State& s) {
        for (uint32_t& row : s.row) row = 0x33333333u;
        sandpile::setCell(s, sandpile::kSide / 2, sandpile::kSide / 2, 4);
        s.grains = (uint16_t)(3 * sandpile::kCells + 1);
    });
    CHECK(!r.release.empty() && r.release[0] >= 115, "the primed pile toppled only %d cells", r.release.empty() ? -1 : r.release[0]);
    const Hits rel = releaseOf(r.hits, kPhrase);
    CHECK((int)rel.size() <= sandpile::kMaxHits && !rel.empty(), "a large release sounded %zu hits", rel.size());
    int loud = 0;
    for (const groove::Hit& h : rel) {
        CHECK(h.tick >= kPhrase - bounds::kReleaseWindowTicks && h.tick < kPhrase, "large avalanche hit at %u", h.tick);
        loud = std::max(loud, (int)h.vel);
    }
    if (!rel.empty()) CHECK(rel.back().vel * 100 <= loud * bounds::kLastOverLoudestPct, "large avalanche: last %u vs loudest %d", rel.back().vel, loud);
    for (int ch = 1; ch < sandpile::kChannels; ++ch) CHECK(groove::minSameChannelGap(rel, ch) >= bounds::kMinSameChannelGap, "large avalanche ch %d gap", ch);
    printf("  large avalanche: %d cells, %zu hits, last at tick %u of %u\n", r.release.empty() ? 0 : r.release[0], rel.size(), rel.empty() ? 0 : rel.back().tick, kPhrase);
}

// A dam far past kMaxHits waves (a full cell on a primed square: 26 waves): waves group in twos, and it still fits its beat and decays.
static void testGroupedRelease() {
    uint8_t k[kKnobs];
    memcpy(k, preset(sandpile::kFill), kKnobs);
    k[sandpile::kPour] = 0;
    const Run r = run(k, kSeeds[0], bounds::kHoldBars, 0, 0, [](sandpile::State& s) {
        for (uint32_t& row : s.row) row = 0x33333333u;
        sandpile::setCell(s, sandpile::kSide / 2, sandpile::kSide / 2, sandpile::kCellMax);
        s.grains = (uint16_t)(3 * sandpile::kCells + sandpile::kCellMax - 3);
    });
    const Hits rel = releaseOf(r.hits, kPhrase);
    CHECK(rel.size() == 13, "a grouped release (26 waves) sounded %zu hits, not 13", rel.size());
    int loud = 0;
    for (const groove::Hit& h : rel) {
        CHECK(h.tick >= kPhrase - bounds::kReleaseWindowTicks && h.tick < kPhrase, "grouped release hit at %u", h.tick);
        loud = std::max(loud, (int)h.vel);
    }
    if (!rel.empty()) CHECK(rel.back().vel * 100 <= loud * bounds::kLastOverLoudestPct, "grouped release: last %u vs loudest %d", rel.back().vel, loud);
    for (int ch = 1; ch < sandpile::kChannels; ++ch) CHECK(groove::minSameChannelGap(rel, ch) >= bounds::kMinSameChannelGap, "grouped ch %d gap", ch);
    printf("  grouped release: %d cells in %zu hits\n", r.release.empty() ? 0 : r.release[0], rel.size());
}

// The release is counted ahead (#293): the grain that dams a primed square lands one step before the window, and
// by the window the plan is done (kPlanWaves waves a tick), so the window tick only reads it.
static void testPlanCountedAhead() {
    uint8_t k[kKnobs];
    memcpy(k, preset(sandpile::kFill), kKnobs);
    k[sandpile::kPour] = 127;
    k[sandpile::kSite] = 0;
    Slot s;
    start(s, &sandpile::kDesc, kSeeds[0], k);
    auto& st = *reinterpret_cast<sandpile::State*>(s.state);
    for (uint32_t& row : st.row) row = 0x33333333u;
    st.acc = 2 << 8;   // two grains owed: the next step drops one for sure
    TimedHit h[64];
    const Tick window = kPhrase - kTicksPerBeat, grain = window - cap::kTicksPerStep;
    Tick t = grain;
    worlds::tick(s, t++, h, 64);
    CHECK(stateOf(s).planStage == sandpile::kPlanCount, "the damming grain did not start the plan (stage %u)", stateOf(s).planStage);
    for (; t < window; ++t) worlds::tick(s, t, h, 64);
    CHECK(stateOf(s).planStage == sandpile::kPlanReady && stateOf(s).planWaves == 9 && stateOf(s).planTotal == 120,
          "plan by the window: stage %u, %u waves, %u cells", stateOf(s).planStage, stateOf(s).planWaves, stateOf(s).planTotal);
    int fired = 0;
    for (; t < kPhrase; ++t) fired += worlds::tick(s, t, h, 64);
    CHECK(fired == 9 && stateOf(s).toppled == 120, "the counted release sounded %d hits, %u cells", fired, stateOf(s).toppled);
}

static void testTrickle() {
    for (uint32_t seed : kSeeds) {
        const Run r = run(preset(sandpile::kFill), seed, bounds::kBars);
        int lo = 1 << 30, hi = 0;
        for (int b = 0; b < bounds::kBars; ++b) {
            const int n = groove::hitsIn(r.hits, b, sandpile::kGrain);
            lo = std::min(lo, n);
            hi = std::max(hi, n);
        }
        CHECK(lo >= bounds::kTrickleMin && hi <= bounds::kTrickleMax, "seed %u: %d..%d grains a bar", seed, lo, hi);
        for (const groove::Hit& h : r.hits)
            if (h.channel == sandpile::kGrain) CHECK(h.rank == 0, "a grain at rank %u", h.rank);
        if (seed == kSeeds[0]) printf("  trickle: %d..%d grains a bar\n", lo, hi);
    }
}

static void testWillItFill() {
    for (uint32_t seed : kSeeds) {
        const Run r = run(preset(sandpile::kFill), seed, bounds::kBars);
        const std::vector<int>& v = r.release;
        CHECK((int)v.size() == bounds::kPhrases, "seed %u: %zu phrases", seed, v.size());
        long long sum = 0, sq = 0;
        int empty = 0, big = 0;
        const int med = median(v);
        for (int x : v) {
            sum += x;
            sq += (long long)x * x;
            empty += x == 0;
            big += med > 0 && x >= bounds::kBigFactor * med;
        }
        const long long n = (long long)v.size();
        // CV >= p%  <=>  100^2 (n sq - sum^2) >= p^2 sum^2
        const long long var = n * sq - sum * sum;
        CHECK(10000 * var >= (long long)bounds::kSizeCvPctMin * bounds::kSizeCvPctMin * sum * sum, "seed %u: release sizes too even: %s", seed, list(v).c_str());
        CHECK(big * bounds::kBigShareDiv >= (int)n, "seed %u: %d of %lld releases are twice the median %d: %s", seed, big, n, med, list(v).c_str());
        CHECK(empty * bounds::kEmptyShareDiv <= (int)n, "seed %u: %d empty releases: %s", seed, empty, list(v).c_str());
        printf("  seed %-8u releases (cells): %s(median %d, big %d, empty %d)\n", seed, list(v).c_str(), med, big, empty);
    }
}

static void testTension() {
    for (uint32_t seed : kSeeds) {
        const Run r = run(preset(sandpile::kFill), seed, bounds::kBars);
        const int med = median(r.release);
        int bigChecked = 0;
        for (int ph = 0; ph < bounds::kPhrases; ++ph) {
            const Tick a = (Tick)ph * kPhrase, w = a + kPhrase - bounds::kReleaseWindowTicks;
            // held: from the downbeat to the release's first hit (the pile only gains)
            Tick firstWave = a + kPhrase;
            for (const groove::Hit& h : r.hits)
                if (h.channel != sandpile::kGrain && h.tick >= w && h.tick < a + kPhrase) { firstWave = h.tick; break; }
            for (Tick t = a + 1; t < firstWave; ++t) CHECK(r.tension[t] >= r.tension[t - 1], "seed %u phrase %d: tension fell at tick %u", seed, ph, t);
            const int rise = (int)r.tension[firstWave - 1] - (int)r.tension[a];
            CHECK(rise * 100 >= bounds::kTensionRisePct * 65535, "seed %u phrase %d: tension rose %d of 65535", seed, ph, rise);
            if (med > 0 && r.release[ph] >= bounds::kBigFactor * med) {
                const int drop = (int)r.tension[firstWave - 1] - (int)r.tension[a + kPhrase - 1];
                CHECK(drop * 100 >= bounds::kTensionDropPct * 65535, "seed %u phrase %d (%d cells): tension dropped %d", seed, ph, r.release[ph], drop);
                ++bigChecked;
            }
        }
        CHECK(bigChecked > 0, "seed %u: no big release to check", seed);
    }
}

static void testContract() {
    for (int p = 0; p < sandpile::kPresets; ++p)
        for (uint8_t m : {(uint8_t)0, (uint8_t)127})
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, bounds::kBars, m);
                CHECK(r.dropped == 0, "%s seed %u Mischief %u: the host dropped %u", name(p), seed, m, r.dropped);
                for (int ch = 0; ch < sandpile::kChannels; ++ch)
                    CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kMinSameChannelGap, "%s seed %u ch %d gap %d", name(p), seed, ch,
                          groove::minSameChannelGap(r.hits, ch));
                for (const groove::Hit& h : r.hits) CHECK(h.vel >= 1 && h.vel <= 127 && h.rank < cap::kRanks, "%s: vel %u rank %u", name(p), h.vel, h.rank);
            }
    CHECK(sandpile::kDesc.stateBytes <= cap::kWorldBytes && sandpile::kDesc.channels <= cap::kWorldChannels, "caps");
}

// Energy: rank is the wave number, so a lower Energy hears a prefix of every release; grains are rank 0.
static void testEnergySubset() {
    const Run r = run(preset(sandpile::kFill), kSeeds[1], bounds::kBars);
    int ranks[cap::kRanks] = {};
    for (const groove::Hit& h : r.hits) ++ranks[h.rank];
    for (int k = 0; k < cap::kRanks; ++k) CHECK(ranks[k] > 0, "no hits of rank %d", k);
    for (int ph = 1; ph <= bounds::kPhrases; ++ph) {
        const Hits rel = releaseOf(r.hits, (Tick)ph * kPhrase);
        for (size_t i = 0; i < rel.size(); ++i) CHECK(rel[i].rank == std::min<size_t>(i, cap::kRanks - 1), "phrase %d hit %zu rank %u", ph, i, rel[i].rank);
    }
    // Energy never touches POUR: the world does not see it, so the grains are the same whatever the host cuts.
}

static void testCycleLoops() {
    for (int p = 0; p < sandpile::kPresets; ++p) {
        const int hold = sandpile::holdBars(preset(p)[sandpile::kHold]);
        for (uint8_t cyc : {(uint8_t)1, (uint8_t)2, (uint8_t)4}) {
            const int period = hold ? std::max<int>(cyc, hold) : cyc;   // lcm for these (powers of two)
            const int bars = 4 * std::max(period, 4);
            const Run r = run(preset(p), kSeeds[0], bars, 0, cyc);
            const Tick len = (Tick)period * kTicksPerBar;
            std::vector<std::string> per(bars / period);
            for (const groove::Hit& h : r.hits) per[h.tick / len] += std::to_string(h.tick % len) + "." + std::to_string(h.channel) + "." + std::to_string(h.vel) + ";";
            for (size_t i = 1; i < per.size(); ++i) CHECK(per[i] == per[0], "%s CYCLE %d: loop %zu differs", name(p), cyc, i);
        }
    }
    const Run m = run(preset(sandpile::kScree), kSeeds[0], 16, 64, 2);
    CHECK(m.mischiefTicks > 0, "Mischief 64 never fired");
    std::string a, b;
    for (const groove::Hit& h : m.hits) {
        const std::string k = std::to_string(h.tick % (2 * kTicksPerBar)) + "." + std::to_string(h.channel) + "." + std::to_string(h.value) + ",";
        (h.tick / (2 * kTicksPerBar) % 2 ? b : a) += k;
    }
    CHECK(a != b, "Mischief 64 with CYCLE 2: loops identical");
}

// Mischief throws a grain (where it lands and how hard), never when: the grains fall on the same ticks, the releases stay in their window.
static void testMischiefKeepsTheTime() {
    for (int p = 0; p < sandpile::kPresets; ++p)
        for (uint32_t seed : kSeeds) {
            const Run a = run(preset(p), seed, bounds::kGoldenBars), b = run(preset(p), seed, bounds::kGoldenBars, 127);
            std::vector<Tick> ga, gb;
            for (const groove::Hit& h : a.hits) if (h.channel == sandpile::kGrain) ga.push_back(h.tick);
            for (const groove::Hit& h : b.hits) if (h.channel == sandpile::kGrain) {
                gb.push_back(h.tick);
                CHECK(h.vel <= bounds::kGrainVelMax, "%s seed %u: a grain at velocity %u", name(p), seed, h.vel);
            }
            CHECK(ga == gb, "%s seed %u: Mischief moved a grain in time", name(p), seed);
            CHECK(b.mischiefTicks > 0, "%s seed %u: Mischief 127 never fired", name(p), seed);
        }
}

// HOLD 0: the pile topples as it goes, waves and grains interleave, and a wave can fall anywhere in the bar.
static void testDrip() {
    const Run r = run(preset(sandpile::kDrip), kSeeds[0], bounds::kBars);
    int waves = 0, early = 0;
    for (const groove::Hit& h : r.hits)
        if (h.channel != sandpile::kGrain) {
            ++waves;
            early += h.tick % kTicksPerBar < kTicksPerBar - kTicksPerBeat;
        }
    CHECK(waves > 0 && early > 0, "Drip: %d waves, %d outside a last beat", waves, early);
    printf("  Drip: %d waves over %d bars, %d outside a bar's last beat\n", waves, bounds::kBars, early);
}

static void testRegistry() {
    CHECK(find(core::unit::Sandpile) == &sandpile::kDesc, "registry row");
    const core::UnitId kCommitted[] = {core::unit::Transport, core::unit::Fireflies, core::unit::Aftershock, core::unit::Sandpile};
    for (core::UnitId id : kCommitted) CHECK(find(id) != nullptr, "committed world id %u missing", id);
}

static void testFace() {
    alignas(8) static uint8_t arena[49152];
    static uint16_t strip[gfx::kWidth * 16];
    gfx::Canvas c(arena, sizeof arena);
    Slot s;
    start(s, &sandpile::kDesc, 3, preset(sandpile::kFill));
    TimedHit h[64];
    for (Tick t = 0; t < kPhrase - 20; ++t) worlds::tick(s, t, h, 64);
    const WorldRect area{300, 100, 360, 340}, page{0, 0, gfx::kWidth, gfx::kHeight};
    size_t worstDraw = 0, worstFace = 0;
    for (int garble = 0; garble < 2; ++garble) {
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (garble) {
            memset(copy, 0xFF, sizeof copy);
            auto* st = reinterpret_cast<sandpile::State*>(copy);
            st->n = 200;
            st->dust = st->dropAge = 0;
            st->aim = 254;
        }
        for (int which = 0; which < 2; ++which) {
            c.begin(0);
            FaceIn in{copy, s.knobs, {}, 0, kNoChannel, 0, 0xE0A040, {0xc8602e}};
            if (which) sandpile::kDesc.face(in, c, page);
            else sandpile::kDesc.draw(copy, c, area, 0xE0A040);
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
    printf("  face: %zu B of commands per frame, scene %zu B\n", worstDraw, worstFace);
}

// The avalanche's path, for the page: the last wave's cells at its front, the ones before it older, none lost, all in the band it began in.
static void testPath() {
    Slot s;
    start(s, &sandpile::kDesc, 3, preset(sandpile::kScree));
    const auto& st = *reinterpret_cast<const sandpile::State*>(s.state);
    TimedHit h[64];
    uint8_t path[sandpile::kSide] = {}, age[sandpile::kCells] = {};
    int waves = 0, grew = 0, first = 0;
    for (Tick t = 0; t < 16 * kTicksPerBar; ++t) {
        const int n = worlds::tick(s, t, h, 64);
        for (int i = 0; i < n; ++i) {
            if (h[i].channel == sandpile::kGrain) continue;
            if (st.hitNo == 1) { memset(path, 0, sizeof path); memset(age, 0, sizeof age); first = h[i].channel; }
            ++waves;
            grew += h[i].channel != first;
            CHECK(st.began == first, "tick %d: the path is of band %d, and it began in %d", (int)t, st.began, first);
            for (int r = 0; r < sandpile::kSide; ++r) {
                path[r] |= st.fell[r];
                CHECK((st.wakeLo[r] | st.wakeHi[r]) == path[r], "tick %d row %d: the path lost a cell", (int)t, r);
                for (int x = 0; x < sandpile::kSide; ++x) {
                    uint8_t& a = age[r * sandpile::kSide + x];
                    a = st.fell[r] >> x & 1 ? 3 : a > 1 ? (uint8_t)(a - 1) : a;
                    CHECK((st.wakeLo[r] >> x & 1) + 2 * (st.wakeHi[r] >> x & 1) == a, "tick %d cell %d,%d: the wrong age", (int)t, r, x);
                }
            }
        }
    }
    CHECK(waves > 8 && grew > 0, "%d waves, %d of them in a larger band than their avalanche began in", waves, grew);
}

// The hopper tells the truth: the cell it marks, and the step it says, are where and when the next grain lands (Mischief's throws included).
static void testAim() {
    for (int p = 0; p < sandpile::kPresets; ++p)
        for (uint8_t mischief : {(uint8_t)0, (uint8_t)96}) {
            Slot s;
            start(s, &sandpile::kDesc, 11, preset(p));
            s.mischief = mischief;
            const auto& st = *reinterpret_cast<const sandpile::State*>(s.state);
            TimedHit h[64];
            uint8_t aim = sandpile::kNoAim, in = 0;
            int landed = 0;
            for (Tick t = 0; t < 4 * kPhrase; ++t) {
                worlds::tick(s, t, h, 64);
                if (t % cap::kTicksPerStep == 0 && t) {
                    const bool fell = st.dropAge == 0;
                    CHECK(fell == (in == 1), "preset %d tick %d: the hopper said a grain in %d steps, and one %s", p, (int)t, in, fell ? "fell" : "did not fall");
                    if (fell) { CHECK(st.lastDrop == aim, "preset %d tick %d: marked cell %d, fell on %d", p, (int)t, aim, st.lastDrop); ++landed; }
                }
                if (t % cap::kTicksPerStep == 1) { aim = st.aim; in = st.aimIn; }
            }
            CHECK(landed > 8, "preset %d: only %d grains", p, landed);
        }
}

static uint64_t hashOf(const Hits& hs) {   // FNV-1a over every hit of a run
    uint64_t x = 1469598103934665603ull;
    auto mix = [&](uint32_t v) { for (int i = 0; i < 4; ++i) { x ^= (v >> (8 * i)) & 255; x *= 1099511628211ull; } };
    for (const groove::Hit& h : hs) { mix(h.tick); mix((uint32_t)h.channel << 24 | h.vel << 16 | h.value << 8 | h.rank); }
    return x;
}

static void testGoldens(const char* path) {
    std::string now;
    for (int p = 0; p < sandpile::kPresets; ++p)
        for (const char* as : {"0", "48", "48 as before"})   // (as before: WorldIn::shyMischief, what a song saved before 2026-12-22 plays; those lines never change)
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, bounds::kGoldenBars, (uint8_t)atoi(as), 0, nullptr, strchr(as, ' ') != nullptr);
                char line[128];
                snprintf(line, sizeof line, "%s|%s|%u|%zu|%016llx\n", name(p), as, seed, r.hits.size(), (unsigned long long)hashOf(r.hits));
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

static void costPerTick() {   // Landslide at full pour: the biggest dams; the release tick (the plan) reported apart
    uint8_t k[kKnobs];
    memcpy(k, preset(sandpile::kLandslide), kKnobs);
    k[sandpile::kPour] = 127;
    Slot s;
    start(s, &sandpile::kDesc, 7, k);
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
    printf("  cost: Sandpile (Landslide, POUR 127) host %lld ns/tick mean, p99 %lld ns, worst %lld ns, over %d ticks; state %u B\n", total / kTicks,
           ns[kTicks * 99 / 100], worst, kTicks, sandpile::kDesc.stateBytes);
}

int main() {
    std::string golden = __FILE__;
    golden = golden.substr(0, golden.find_last_of('/') + 1) + "golden/sandpile_hits.golden";
    testWillItFill();
    testFillsEndOnTheOne();
    testLargeAvalanche();
    testGroupedRelease();
    testPlanCountedAhead();
    testTrickle();
    testTension();
    testContract();
    testEnergySubset();
    testCycleLoops();
    testMischiefKeepsTheTime();
    testDrip();
    testRegistry();
    testFace();
    testPath();
    testAim();
    testGoldens(golden.c_str());
    costPerTick();
    printf(g_fail ? "sandpile: %d FAILED\n" : "sandpile: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
