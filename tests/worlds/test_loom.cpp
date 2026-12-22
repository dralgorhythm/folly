// Loom (W06): every preset inside LoomBounds.h (grid, density, silence, exact period, Energy floor), the draft's
// own properties (FLOAT nests, SHIFT 0 is unison, the shuttle's strum turns each pick, rank = the float's place in a
// twill), Mischief as thread errors, exact CYCLE loops, the Energy subset rule, the faces on a garbled copy, hit
// goldens (every preset x 3 seeds x 16 bars, Mischief 0 and 48) and the host cost per tick. The same binary runs
// under WASM (node) against the same golden file.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <set>
#include <string>
#include <vector>

#include "GrooveProxy.h"
#include "LoomBounds.h"
#include "gfx/Canvas.h"
#include "worlds/Loom.h"
#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace worlds;
using groove::Hits;
constexpr uint32_t kSeeds[bounds::kSeeds] = {1, 0xC0FFEE, 20261221};
static_assert(sizeof(bounds::kPeriod) / sizeof(bounds::kPeriod[0]) == loom::kPresets, "a period bound per preset");

static const uint8_t* preset(int p) { return loom::kPreset[p].knobs; }
static const char* name(int p) { return loom::kPreset[p].name; }

struct Run {
    Hits hits;
    std::vector<uint16_t> tension, phase, spread;
    int mischiefTicks = 0;
    uint32_t dropped = 0;
};

static Run run(const uint8_t* knobs, uint32_t seed, int bars, uint8_t mischief = 0, uint8_t cycle = 0, bool shy = false) {
    Run r;
    Slot s;
    start(s, &loom::kDesc, seed, knobs);
    s.mischief = mischief;
    s.shyMischief = shy;
    setCycle(s, cycle);
    TimedHit h[64];
    for (Tick t = 0; t < (Tick)bars * kTicksPerBar; ++t) {
        const int n = worlds::tick(s, t, h, 64);
        for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        r.tension.push_back(s.readings[0]);
        r.phase.push_back(s.readings[1]);
        r.spread.push_back(s.readings[2]);
        r.mischiefTicks += s.mischiefFired;
    }
    r.dropped = s.dropped;
    return r;
}

static std::string key(const groove::Hit& h) { return std::to_string(h.tick) + "." + std::to_string(h.channel); }

static void testGroove() {
    for (int p = 0; p < loom::kPresets; ++p)
        for (uint32_t seed : kSeeds) {
            const Run r = run(preset(p), seed, bounds::kBars);
            CHECK(r.dropped == 0, "%s seed %u: the host dropped %u", name(p), seed, r.dropped);
            CHECK(r.mischiefTicks == 0, "%s: Mischief 0 fired", name(p));
            for (const groove::Hit& h : r.hits) {
                const int late = (int)(h.tick % cap::kTicksPerStep);
                CHECK(late <= bounds::kLateMaxTicks, "%s: a hit %d ticks after its 16th", name(p), late);
                CHECK(h.vel >= 1 && h.vel <= 127 && h.rank < cap::kRanks && h.value <= 127, "%s: hit out of range", name(p));
            }
            int lo = 1 << 30, hi = 0, gapMax = 0;
            for (int ch = 0; ch < loom::kWarps; ++ch) {
                for (int b = 0; b < bounds::kBars; ++b) {
                    const int n = groove::hitsIn(r.hits, b, ch);
                    lo = std::min(lo, n);
                    hi = std::max(hi, n);
                    int rank0 = 0;
                    for (const groove::Hit& h : r.hits) rank0 += h.channel == ch && h.rank == 0 && (int)(h.tick / kTicksPerBar) == b;
                    CHECK(rank0 >= bounds::kRank0PerChannelPerBarMin, "%s ch %d bar %d: no crossing at the lowest Energy", name(p), ch, b);
                }
                Hits one;
                for (const groove::Hit& h : r.hits) if (h.channel == ch) one.push_back(h);
                gapMax = std::max(gapMax, groove::longestSilence(one, 0, (uint32_t)bounds::kBars * kTicksPerBar));
                CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kMinSameChannelGap, "%s ch %d gap", name(p), ch);
            }
            CHECK(lo >= bounds::kChannelHitsMin && hi <= bounds::kChannelHitsMax, "%s: %d..%d hits a channel a bar", name(p), lo, hi);
            CHECK(gapMax <= bounds::kChannelSilenceMax, "%s: a channel silent %d ticks", name(p), gapMax);
            if (seed == kSeeds[0]) printf("  %-12s %d..%d hits a channel a bar, longest channel silence %d ticks, period %d\n", name(p), lo, hi, gapMax,
                                          loom::period(loom::decode(preset(p))));
        }
}

// The cloth repeats every period picks at Mischief 0 (the warps each pick lifts), the hit list exactly every period
// picks rounded up to an even count (the shuttle turns each pick), and the seed changes nothing.
static void testPeriod() {
    for (int p = 0; p < loom::kPresets; ++p) {
        const loom::Draft d = loom::decode(preset(p));
        const int per = loom::period(d);
        CHECK(per == bounds::kPeriod[p], "%s: period %d, the draft promises %d", name(p), per, bounds::kPeriod[p]);
        for (uint32_t pk = 0; pk < 64; ++pk) CHECK(loom::liftedAt(d, pk) == loom::liftedAt(d, pk + (uint32_t)per), "%s: pick %u", name(p), pk);
        const Tick len = (Tick)(per % 2 ? 2 * per : per) * cap::kTicksPerStep;
        const Run r = run(preset(p), kSeeds[0], bounds::kBars), o = run(preset(p), kSeeds[2], bounds::kBars);
        std::vector<std::string> cyc((size_t)(bounds::kBars * kTicksPerBar / len));
        for (const groove::Hit& h : r.hits) {
            const size_t i = h.tick / len;
            if (i < cyc.size()) cyc[i] += std::to_string(h.tick % len) + "." + std::to_string(h.channel) + "." + std::to_string(h.vel) + "." + std::to_string(h.rank) + "." + std::to_string(h.value) + ";";
        }
        // the float counters start at the reset, so compare from the second repeat on
        for (size_t i = 2; i < cyc.size(); ++i) CHECK(cyc[i] == cyc[1], "%s: repeat %zu differs", name(p), i);
        CHECK(r.hits.size() == o.hits.size() && std::equal(r.hits.begin(), r.hits.end(), o.hits.begin(), [](const groove::Hit& x, const groove::Hit& y) {
                  return x.tick == y.tick && x.channel == y.channel && x.vel == y.vel && x.rank == y.rank;
              }), "%s: the seed changed the cloth at Mischief 0", name(p));
        if (16 % per) CHECK(!groove::barsEqual(r.hits, 1, 2), "%s: a %d-pick draft should drift over the bar", name(p), per);
    }
}

static void testDraft() {
    uint8_t k[kKnobs];
    // FLOAT nests: every hit at FLOAT d is a hit at d + 1, for every weave, threading and treadling.
    for (int wv = 0; wv < loom::kWeaves; ++wv)
        for (uint8_t sh : {(uint8_t)0, (uint8_t)24, (uint8_t)56})
            for (uint8_t rp : {(uint8_t)35, (uint8_t)127}) {
                const int S = loom::shafts((uint8_t)wv);
                std::set<std::string> prev;
                int prevN = 0;
                for (int d = 1; d < S; ++d) {
                    k[loom::kWeave] = (uint8_t)(wv * 16 + 8);
                    k[loom::kShift] = sh;
                    k[loom::kRepeat] = rp;
                    k[loom::kFloat] = (uint8_t)(((d - 1) * 128 + S - 2) / (S - 1));   // the knob's lowest value for depth d
                    CHECK(loom::decode(k).depth == d, "weave %d: FLOAT knob %u decodes depth %d, not %d", wv, k[loom::kFloat], loom::decode(k).depth, d);
                    const Run r = run(k, kSeeds[0], 2);
                    std::set<std::string> now;
                    for (const groove::Hit& h : r.hits) now.insert(key(h));
                    for (const std::string& x : prev) CHECK(now.count(x), "weave %d SHIFT %u REPEAT %u: a FLOAT %d hit left at %d", wv, sh, rp, d - 1, d);
                    CHECK((int)now.size() >= prevN, "weave %d: FLOAT thinned", wv);
                    prev = now;
                    prevN = (int)now.size();
                }
            }
    // SHIFT 0: one shaft carries every warp, so all eight lift together.
    memcpy(k, preset(loom::kHerringbone), kKnobs);
    k[loom::kShift] = 0;
    for (uint32_t pk = 0; pk < 32; ++pk) {
        const uint8_t up = loom::liftedAt(loom::decode(k), pk);
        CHECK(up == 0 || up == 0xFF, "SHIFT 0 pick %u lifts %02x", pk, up);
    }
    // The shuttle: warp 0 first on even picks, last on odd ones, never later than its flight.
    for (uint32_t pk = 0; pk < 4; ++pk)
        for (int w = 0; w < loom::kWarps; ++w) {
            const Tick t = loom::crossAt(pk, w);
            CHECK(t <= loom::kFlight, "shuttle late");
            CHECK(t == loom::crossAt(pk ^ 1, loom::kWarps - 1 - w), "the shuttle's way back mirrors its way out");
        }
    // In a straight twill, rank is the float's place: the crossing is rank 0, each pick after it one more.
    memcpy(k, preset(loom::kHerringbone), kKnobs);
    k[loom::kRepeat] = 127;
    k[loom::kFloat] = 127;   // 3 up 1 down
    const Run r = run(k, kSeeds[0], 2);
    for (const groove::Hit& h : r.hits) CHECK(h.rank * 127 / 7 == h.value || h.tick < 4 * cap::kTicksPerStep, "twill: rank %d value %d at %u ch %d", h.rank, h.value, h.tick, h.channel);
    // Velocity falls along the float.
    for (const groove::Hit& h : r.hits) CHECK(h.rank == 0 ? h.vel >= 100 : h.vel < 100, "twill: rank %d vel %d", h.rank, h.vel);
}

static void testReadings() {
    for (int p = 0; p < loom::kPresets; ++p) {
        const Run r = run(preset(p), kSeeds[0], 2);
        const int per = bounds::kPeriod[p];
        for (Tick t = 0; t < (Tick)2 * kTicksPerBar; t += cap::kTicksPerStep) {
            const int pick = (int)(t / cap::kTicksPerStep);
            CHECK(r.phase[t] == (uint16_t)((pick % per) * 65536 / per), "%s: phase at pick %d", name(p), pick);
            const int up = __builtin_popcount(loom::liftedAt(loom::decode(preset(p)), (uint32_t)pick));
            CHECK(r.spread[t] == up * 65535 / loom::kWarps, "%s: spread at pick %d", name(p), pick);
        }
    }
    // Tension follows FLOAT: a longer float reads higher.
    uint8_t k[kKnobs];
    memcpy(k, preset(loom::kHerringbone), kKnobs);
    k[loom::kRepeat] = 127;
    uint32_t last = 0;
    for (uint8_t f : {(uint8_t)0, (uint8_t)64, (uint8_t)127}) {
        k[loom::kFloat] = f;
        const Run r = run(k, kSeeds[0], 2);
        uint32_t mx = 0;
        for (size_t i = kTicksPerBar; i < r.tension.size(); ++i) mx = std::max<uint32_t>(mx, r.tension[i]);
        CHECK(mx > last, "FLOAT %u: tension %u not above %u", f, mx, last);
        last = mx;
    }
}

// The demo deputy's additions: readings that a LISTEN can hear, the comb's accent, the strum's order.
static void testDeputyAdditions() {
    const int bars = 8;
    for (int rd = 0; rd < cap::kReadings; ++rd) {
        int best = 0;
        for (int p = 0; p < loom::kPresets; ++p) {
            const Run r = run(preset(p), kSeeds[0], bars);
            const std::vector<uint16_t>& v = rd == 0 ? r.tension : rd == 1 ? r.phase : r.spread;
            const int span = (int)*std::max_element(v.begin() + kTicksPerBar, v.end()) - (int)*std::min_element(v.begin() + kTicksPerBar, v.end());
            best = std::max(best, span * 100 / 65535);
        }
        CHECK(best >= bounds::kReadingMovePct, "%s moves only %d%% in its liveliest preset", loom::kDesc.readingName[rd], best);
        printf("  %-8s moves %d%% of full scale (liveliest preset, %d bars)\n", loom::kDesc.readingName[rd], best, bars);
    }
    const Run h = run(preset(loom::kHerringbone), kSeeds[0], 4);
    const Tick perT = (Tick)bounds::kPeriod[loom::kHerringbone] * cap::kTicksPerStep;
    const auto t0 = h.tension.begin() + kTicksPerBar, t1 = t0 + perT;
    const int span = ((int)*std::max_element(t0, t1) - (int)*std::min_element(t0, t1)) * 100 / 65535;
    CHECK(span >= bounds::kHerringboneTensionSpanPct, "Herringbone TENSION spans %d%% of a period", span);
    int falls = 0;
    for (Tick t = kTicksPerBar + 1; t < kTicksPerBar + 3 * perT; ++t) falls += h.phase[t] < h.phase[t - 1];
    CHECK(falls == 3, "Herringbone PHASE fell %d times over 3 repeats", falls);
    for (int p = 0; p <= loom::kPresets; ++p) {   // every preset, then a 3-up twill (ranks 0..2)
        uint8_t k[kKnobs];
        memcpy(k, preset(p < loom::kPresets ? p : loom::kHerringbone), kKnobs);
        if (p == loom::kPresets) k[loom::kFloat] = 127;
        const Run r = run(k, kSeeds[0], bounds::kBars);
        long s0 = 0, n0 = 0, s2 = 0, n2 = 0;
        for (const groove::Hit& x : r.hits) {
            if (x.rank == 0) { s0 += x.vel; ++n0; }
            if (x.rank >= 2) { s2 += x.vel; ++n2; }
        }
        if (n0 && n2) CHECK(s0 / n0 >= s2 / n2 + bounds::kAccentGap, "accent: crossings %ld vs ranks 2+ %ld", s0 / n0, s2 / n2);
        // the strum: per pick, hits in channel order (up on even picks, down on odd), within kFlight
        for (size_t i = 0; i < r.hits.size();) {
            const uint32_t pick = r.hits[i].tick / cap::kTicksPerStep;
            size_t j = i;
            while (j < r.hits.size() && r.hits[j].tick / cap::kTicksPerStep == pick) ++j;
            CHECK(r.hits[j - 1].tick - r.hits[i].tick <= loom::kFlight, "pick %u spans %u ticks", pick, r.hits[j - 1].tick - r.hits[i].tick);
            for (size_t q = i + 1; q < j; ++q)
                CHECK(pick & 1 ? r.hits[q].channel < r.hits[q - 1].channel : r.hits[q].channel > r.hits[q - 1].channel, "pick %u strums out of order", pick);
            i = j;
        }
    }
}

static void testMischief() {
    for (int p = 0; p < loom::kPresets; ++p) {
        const Run base = run(preset(p), kSeeds[1], bounds::kBars);
        std::set<std::string> plain;
        for (const groove::Hit& h : base.hits) plain.insert(key(h));
        const Run m = run(preset(p), kSeeds[1], bounds::kBars, 127);
        CHECK(m.mischiefTicks > 0, "%s: Mischief 127 never fired", name(p));
        std::set<std::string> now;
        for (const groove::Hit& h : m.hits) {
            now.insert(key(h));
            if (!plain.count(key(h))) CHECK(h.vel <= bounds::kGhostVelMax && h.rank == bounds::kGhostRank, "%s: a caught warp at vel %d rank %d", name(p), h.vel, h.rank);
        }
        for (const groove::Hit& h : base.hits)
            if (h.tick % kTicksPerBeat <= loom::kFlight && h.rank == 0) CHECK(now.count(key(h)), "%s: Mischief broke a crossing on the beat at tick %u", name(p), h.tick);
        int changed = 0;
        for (const std::string& x : plain) changed += !now.count(x);
        for (const std::string& x : now) changed += !plain.count(x);
        const int cells = bounds::kBars * 16 * loom::kWarps;
        CHECK(changed * bounds::kErrorShareDivMin <= cells && changed > 0, "%s: %d of %d warp-picks changed", name(p), changed, cells);
    }
}

static void testCycleLoops() {
    for (int p = 0; p < loom::kPresets; ++p)
        for (uint8_t cyc : {(uint8_t)1, (uint8_t)2}) {
            const Run r = run(preset(p), kSeeds[0], bounds::kBars, 0, cyc);
            const Tick len = cyc * kTicksPerBar;
            std::vector<std::string> per(bounds::kBars / cyc);
            for (const groove::Hit& h : r.hits) per[h.tick / len] += std::to_string(h.tick % len) + "." + std::to_string(h.channel) + "." + std::to_string(h.vel) + ";";
            for (size_t i = 1; i < per.size(); ++i) CHECK(per[i] == per[0], "%s CYCLE %d: cycle %zu differs", name(p), cyc, i);
        }
    const Run m = run(preset(loom::kHerringbone), kSeeds[0], bounds::kBars, 64, 2);
    std::string a, b;
    for (const groove::Hit& h : m.hits) {
        const std::string k = std::to_string(h.tick % (2 * kTicksPerBar)) + "." + std::to_string(h.channel) + ",";
        if (h.tick < 2 * kTicksPerBar) a += k;
        else if (h.tick < 4 * kTicksPerBar) b += k;
    }
    CHECK(a != b, "Mischief 64 with CYCLE 2: cycles identical");
}

static void testEnergySubset() {
    for (int p = 0; p < loom::kPresets; ++p) {
        const Run r = run(preset(p), kSeeds[1], bounds::kBars);
        for (int e = 0; e + 1 < cap::kRanks; ++e)
            for (const groove::Hit& h : r.hits)
                if (sounds(h.rank, (uint8_t)e)) CHECK(sounds(h.rank, (uint8_t)(e + 1)), "Energy %d hit missing at %d", e, e + 1);
    }
    // a 3-up twill uses ranks 0..2 (crossing, then the float), so Energy thins floats from the tail
    uint8_t k[kKnobs];
    memcpy(k, preset(loom::kHerringbone), kKnobs);
    k[loom::kFloat] = 127;
    const Run r = run(k, kSeeds[1], 2);
    int ranks[cap::kRanks] = {};
    for (const groove::Hit& h : r.hits) ranks[h.rank]++;
    CHECK(ranks[0] && ranks[1] && ranks[2] && ranks[0] >= ranks[1] && ranks[1] >= ranks[2], "twill 3/1 ranks %d %d %d", ranks[0], ranks[1], ranks[2]);
}

static void testRegistry() {
    CHECK(find(core::unit::Loom) == &loom::kDesc, "registry row");
    CHECK(loom::kDesc.stateBytes <= cap::kWorldBytes && loom::kDesc.channels <= cap::kWorldChannels, "caps");
    const core::UnitId kCommitted[] = {core::unit::Transport, core::unit::Fireflies, core::unit::Aftershock, core::unit::Sandpile, core::unit::Loom};
    for (core::UnitId id : kCommitted) CHECK(find(id) != nullptr, "committed world id %u missing", id);
}

static void testFaces() {
    alignas(8) static uint8_t arena[65536];
    static uint16_t strip[gfx::kWidth * 16];
    gfx::Canvas c(arena, sizeof arena);
    Slot s;
    start(s, &loom::kDesc, 3, preset(loom::kSatin));
    s.mischief = 127;
    TimedHit h[64];
    for (Tick t = 0; t < 11 * cap::kTicksPerStep + 5; ++t) worlds::tick(s, t, h, 64);
    for (int garble = 0; garble < 2; ++garble) {
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (garble) {
            auto* st = reinterpret_cast<loom::State*>(copy);
            st->d.weave = 250;
            st->d.repeat = 1;
            st->d.depth = 200;
            st->d.shift = 255;
            st->pick = 0xFFFFFFFFu;
            st->sinceSlip = 0;
        }
        for (int which = 0; which < 2; ++which) {
            c.begin(0);
            if (which) {
                FaceIn in{};
                in.st = copy;
                in.knobs = s.knobs;
                in.readings[0] = 65535;
                in.channel = kNoChannel;
                loom::kDesc.face(in, c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
            } else {
                loom::kDesc.draw(copy, c, WorldRect{300, 100, 360, 340}, 0xA0C050);
            }
            CHECK(!c.overflowed(), "face %d overflowed the arena", which);
            int lit = 0;
            for (int y0 = 0; y0 < gfx::kHeight; y0 += 16) {
                c.raster(strip, y0, 16);
                for (int i = 0; i < gfx::kWidth * 16; ++i) lit += strip[i] != 0;
            }
            CHECK(lit > 0, "face %d drew nothing", which);
            if (!garble) printf("  %s: %zu B of commands per frame\n", which ? "scene" : "small face", c.used());
        }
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
    for (int p = 0; p < loom::kPresets; ++p)
        for (const char* as : {"0", "48", "48 as before"})   // (as before: WorldIn::shyMischief, what a song saved before 2026-12-22 plays; those lines never change)
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, bounds::kBars, (uint8_t)atoi(as), 0, strchr(as, ' ') != nullptr);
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

static void costPerTick() {   // the dearest: a satin 8 with thread errors drawn on every pick
    Slot s;
    uint8_t k[kKnobs] = {120, 24, 127, 127};
    start(s, &loom::kDesc, 7, k);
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
    printf("  cost: Loom (satin 8, Mischief 64) host %lld ns/tick mean, p99 %lld ns, over %d ticks; state %u B\n", total / kTicks, ns[kTicks * 99 / 100], kTicks,
           loom::kDesc.stateBytes);
}

int main() {
    std::string golden = __FILE__;
    golden = golden.substr(0, golden.find_last_of('/') + 1) + "golden/loom_hits.golden";
    testGroove();
    testPeriod();
    testDraft();
    testReadings();
    testDeputyAdditions();
    testMischief();
    testCycleLoops();
    testEnergySubset();
    testRegistry();
    testFaces();
    testGoldens(golden.c_str());
    costPerTick();
    printf(g_fail ? "loom: %d FAILED\n" : "loom: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
