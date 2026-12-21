// Ringing (W03): the plain courses of every method at every stage (RingingBounds.h), rows as permutations, the cover, strike
// spacing and the handstroke gap, the bar, the build and release of TENSION, conducting through the input bus, Mischief's
// calls and clips, seed independence, exact CYCLE loops, the Energy subset rule, both faces on a garbled copy, hit goldens
// (every preset x 3 seeds x 16 bars, Mischief 0 and 48) and the host cost per tick. The same binary runs under WASM (node).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "GrooveProxy.h"
#include "RingingBounds.h"
#include "gfx/Canvas.h"
#include "worlds/Registry.h"
#include "worlds/Ringing.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace worlds;
using groove::Hits;
constexpr uint32_t kSeeds[bounds::kSeeds] = {1, 0xC0FFEE, 20261219};

struct Run {
    Hits hits;
    std::vector<uint16_t> tension;
    int mischiefTicks = 0;
    uint32_t dropped = 0;
};

static Run run(const uint8_t* knobs, uint32_t seed, Tick ticks, uint8_t mischief = 0, uint8_t cycle = 0, const std::vector<Tick>& heard = {}) {
    Run r;
    Slot s;
    start(s, &ringing::kDesc, seed, knobs);
    s.mischief = mischief;
    setCycle(s, cycle);
    TimedHit h[64];
    size_t next = 0;
    for (Tick t = 0; t < ticks; ++t) {
        WorldHit in[1] = {{0, 100, 64, 0}};
        const bool hear = next < heard.size() && heard[next] == t;
        next += hear;
        const int n = worlds::tick(s, t, h, 64, hear ? in : nullptr, hear);
        for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        r.tension.push_back(s.readings[0]);
        r.mischiefTicks += s.mischiefFired;
    }
    r.dropped = s.dropped;
    return r;
}

static void knobsFor(uint8_t* k, int method, int bells, int rate = 100, int tap = 0) {
    k[ringing::kMethod] = (uint8_t)(method * 128 / ringing::kMethods + 1);
    k[ringing::kBells] = (uint8_t)((bells - ringing::kMinBells) * 128 / (ringing::kMaxBells - ringing::kMinBells + 1) + 1);
    k[ringing::kRate] = (uint8_t)rate;
    k[ringing::kTap] = (uint8_t)tap;
}

static const uint8_t* preset(int p) { return ringing::kPreset[p].knobs; }
static const char* name(int p) { return ringing::kPreset[p].name; }

// Rows as rung: each n consecutive hits (Mischief 0 and BELLS steady, so a row is exactly n strikes).
static std::vector<std::vector<int>> rows(const Hits& h, int n) {
    std::vector<std::vector<int>> out;
    for (size_t i = 0; i + n <= h.size(); i += n) {
        std::vector<int> r;
        for (int p = 0; p < n; ++p) r.push_back(h[i + p].channel);
        out.push_back(r);
    }
    return out;
}

static bool isRounds(const std::vector<int>& r) {
    for (size_t p = 0; p < r.size(); ++p)
        if (r[p] != (int)p) return false;
    return true;
}

static void testKnobMaps() {
    for (int m = 0; m < ringing::kMethods; ++m)
        for (int b = ringing::kMinBells; b <= ringing::kMaxBells; ++b) {
            uint8_t k[kKnobs];
            knobsFor(k, m, b);
            CHECK(ringing::methodOf(k[ringing::kMethod]) == m && ringing::bellsOf(k[ringing::kBells]) == b, "knob map %d %d", m, b);
        }
    CHECK(ringing::methodOf(127) == ringing::kMethods - 1 && ringing::bellsOf(127) == ringing::kMaxBells, "knob tops");
    CHECK(ringing::strikeTicks(100) == (uint32_t)cap::kTicksPerStep && ringing::gapTicks(100) == 0 && ringing::gapTicks(80) == 24, "rate/gap");
    CHECK(ringing::tapOf(0) == ringing::kTapBell && ringing::tapOf(127) == ringing::kTapPlace, "tap");
}

// Every method at every stage rings its plain course: rounds come back after exactly the course, never sooner.
static void testCourses() {
    for (const bounds::Course& c : bounds::kCourses) {
        uint8_t k[kKnobs];
        knobsFor(k, c.method, c.bells);
        const int w = ringing::working((uint8_t)c.method, (uint8_t)c.bells);
        CHECK(ringing::courseRows((uint8_t)c.method, (uint8_t)w) == c.rows, "method %d on %d: courseRows %u, want %d", c.method, c.bells,
              ringing::courseRows((uint8_t)c.method, (uint8_t)w), c.rows);
        const Run r = run(k, kSeeds[0], (Tick)(c.rows + 2) * c.bells * cap::kTicksPerStep + 1);
        const auto rs = rows(r.hits, c.bells);
        CHECK((int)rs.size() > c.rows, "method %d on %d: %zu rows", c.method, c.bells, rs.size());
        int home = -1, peak = 0;
        for (size_t i = 0; i < rs.size(); ++i) {
            std::vector<int> sorted = rs[i];
            std::sort(sorted.begin(), sorted.end());
            CHECK(isRounds(sorted), "method %d on %d: row %zu is not a permutation", c.method, c.bells, i);
            if (w < c.bells) CHECK(rs[i].back() == c.bells - 1, "method %d on %d: the cover rang in place %d", c.method, c.bells, (int)(std::find(rs[i].begin(), rs[i].end(), c.bells - 1) - rs[i].begin()));
            if (i && home < 0 && isRounds(rs[i])) home = (int)i;
        }
        CHECK(home == c.rows, "method %d on %d: home to rounds after %d rows, want %d", c.method, c.bells, home, c.rows);
        for (uint16_t t : r.tension) peak = std::max(peak, (int)t);
        CHECK(peak * 100 >= bounds::kTensionPeakPct * 65535, "method %d on %d: tension peaks at %d%%", c.method, c.bells, peak * 100 / 65535);
        CHECK(r.tension[0] == 0, "method %d on %d: tension at rounds", c.method, c.bells);
    }
}

// Strikes are RATE apart, and the GAP falls only before a handstroke: every second row.
static void testSpacing() {
    for (int detent = 0; detent < 7; ++detent)
        for (int tap : {0, 127}) {
            const int rate = (detent * 128 + 64) / 7, gap = tap;
            uint8_t k[kKnobs];
            knobsFor(k, ringing::kBob, 6, rate, tap);
            const uint32_t strike = ringing::strikeTicks((uint8_t)rate), g = ringing::gapTicks((uint8_t)rate);
            const Run r = run(k, kSeeds[0], 8 * kTicksPerBar);
            for (size_t i = 1; i < r.hits.size(); ++i) {
                const uint32_t want = strike + (i % 12 == 0 ? g : 0);
                CHECK(r.hits[i].tick - r.hits[i - 1].tick == want, "rate %d gap %d: strike %zu %u after the last, want %u", rate, gap, i,
                      r.hits[i].tick - r.hits[i - 1].tick, want);
            }
            for (int ch = 0; ch < 6; ++ch) CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kMinSameChannelGap, "gap ch %d", ch);
        }
}

// Four and eight bells (and six and eight with a cover) sit on the bar at 16ths: every row starts on a beat.
static void testOnTheBar() {
    const int cases[][2] = {{ringing::kBob, 4}, {ringing::kBob, 8}, {ringing::kGrandsire, 8}, {ringing::kStedman, 8}, {ringing::kHunt, 4}};
    for (const auto& cs : cases) {
        uint8_t k[kKnobs];
        knobsFor(k, cs[0], cs[1]);
        const Run r = run(k, kSeeds[0], bounds::kBars * kTicksPerBar);
        for (size_t i = 0; i < r.hits.size(); i += cs[1]) CHECK(r.hits[i].tick % kTicksPerBeat == 0, "method %d on %d: row %zu off the beat", cs[0], cs[1], i / cs[1]);
        for (int b = 0; b < bounds::kBars; ++b) CHECK(groove::hitsIn(r.hits, b, -1) == 16, "method %d on %d: bar %d", cs[0], cs[1], b);
    }
}

static void testHitFields() {
    const Run r = run(preset(ringing::kEvensong), kSeeds[0], 4 * kTicksPerBar);
    for (size_t i = 0; i < r.hits.size(); ++i) {
        const groove::Hit& h = r.hits[i];
        const int place = (int)(i % 8);
        CHECK(h.value == place * 127 / 7, "hit %zu value %d for place %d", i, h.value, place);
        const int b = (int)(h.tick % kTicksPerBar);
        const int want = b % 96 == 0 ? 0 : b % 48 == 0 ? 1 : b % 24 == 0 ? 2 : 3;
        CHECK(h.rank == want, "hit %zu rank %d at %d", i, h.rank, b);
        const bool hand = (i / 8) % 2 == 0;
        CHECK(h.vel == 84 + 4 * h.channel + (hand && place == 0 ? 12 : 0) && h.vel <= 127, "hit %zu vel %d", i, h.vel);
    }
}

static void testGroove() {
    for (int p = 0; p < ringing::kPresets; ++p)
        for (uint32_t seed : kSeeds)
            for (uint8_t m : {(uint8_t)0, (uint8_t)127}) {
                const Run r = run(preset(p), seed, bounds::kBars * kTicksPerBar, m);
                CHECK(r.dropped == 0, "%s: the host dropped %u", name(p), r.dropped);
                int lo = 1 << 30, hi = 0;
                for (int b = 0; b < bounds::kBars; ++b) {
                    lo = std::min(lo, groove::hitsIn(r.hits, b, -1));
                    hi = std::max(hi, groove::hitsIn(r.hits, b, -1));
                }
                const uint32_t strike = ringing::strikeTicks(preset(p)[ringing::kRate]);
                // the range holds at Mischief 0; with Mischief on, testSeedAndMischief holds each bar to the Mischief 0 run
                if (!m) CHECK(lo >= bounds::kGrooveHitsMin && hi <= (strike < (uint32_t)cap::kTicksPerStep ? bounds::kGrooveHitsMax : bounds::kHitsAt16thMax),
                              "%s seed %u: %d..%d hits a bar", name(p), seed, lo, hi);
                const int most = (int)(strike + ringing::gapTicks(preset(p)[ringing::kRate])) + 2 * bounds::kClipTicks;
                const int sil = groove::longestSilence(r.hits, 0, bounds::kBars * kTicksPerBar);
                CHECK(sil <= most, "%s seed %u M%u: silence %d > %d", name(p), seed, m, sil, most);
                for (int ch = 0; ch < cap::kWorldChannels; ++ch)
                    CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kMinSameChannelGap, "%s M%u ch %d gap", name(p), m, ch);
                if (seed == kSeeds[0] && !m) printf("  %-13s %2d..%2d hits a bar, longest silence %d ticks\n", name(p), lo, hi, sil);
            }
}

static void testSeedAndMischief() {
    for (int p = 0; p < ringing::kPresets; ++p) {
        const Run a = run(preset(p), kSeeds[0], bounds::kBars * kTicksPerBar), b = run(preset(p), kSeeds[2], bounds::kBars * kTicksPerBar);
        CHECK(a.hits.size() == b.hits.size() && std::equal(a.hits.begin(), a.hits.end(), b.hits.begin(), [](const groove::Hit& x, const groove::Hit& y) {
                  return x.tick == y.tick && x.channel == y.channel && x.vel == y.vel;
              }), "%s: the seed changed the ringing at Mischief 0", name(p));
        CHECK(a.mischiefTicks == 0, "%s: mischief fired at 0", name(p));
        const Run m = run(preset(p), kSeeds[1], bounds::kBars * kTicksPerBar, 127);
        CHECK(m.mischiefTicks > 0, "%s: Mischief 127 never fired", name(p));
        for (int bar = 0; bar < bounds::kBars; ++bar)
            CHECK(abs(groove::hitsIn(m.hits, bar, -1) - groove::hitsIn(a.hits, bar, -1)) <= bounds::kMischiefHitsDelta, "%s: Mischief moved bar %d's count", name(p), bar);
    }
    // A call at Mischief: rows stay permutations (Plain Bob Minor, every call a coin flip at the top)
    uint8_t k[kKnobs];
    knobsFor(k, ringing::kBob, 6);
    Slot s;
    start(s, &ringing::kDesc, 9, k);
    s.mischief = 127;
    TimedHit h[64];
    int calls = 0;
    for (Tick t = 0; t < 64 * kTicksPerBar; ++t) {
        worlds::tick(s, t, h, 64);
        const auto& st = *reinterpret_cast<const ringing::State*>(s.state);
        uint8_t seen = 0;
        for (int p = 0; p < st.n; ++p) seen |= (uint8_t)(1u << st.row[p]);
        CHECK(seen == 0x3F, "a call broke the row at tick %u", t);
        calls += st.change == 0 && st.place == 0 && st.wait == cap::kTicksPerStep && st.lastCall;
    }
    CHECK(calls > 0, "Mischief 127 never called a lead end");
}

// The followed lane conducts: a heard hit calls a bob at the next lead end, and only that lead end changes.
static void testConducting() {
    uint8_t k[kKnobs];
    knobsFor(k, ringing::kBob, 6);
    const Tick total = 40 * kTicksPerBar;
    const Run plain = run(k, kSeeds[0], total);
    const Run bob = run(k, kSeeds[0], total, 0, 0, {(Tick)100});
    const auto a = rows(plain.hits, 6), b = rows(bob.hits, 6);
    // the lead (12 rows) is still plain; the bob makes 14 at the lead end, so row 12 differs and every row before it agrees
    for (int i = 0; i <= 11; ++i) CHECK(a[i] == b[i], "row %d changed before the call", i);
    CHECK(a[12] != b[12], "the bob changed nothing at the lead end");
    const std::vector<int> bobHead = {0, 1, 2, 4, 5, 3};   // 14 on the lead end row 132546: bobbed lead head 123564 (plain, 12: 135264)
    CHECK(b[12] == bobHead, "bobbed lead head %d%d%d%d%d%d", b[12][0] + 1, b[12][1] + 1, b[12][2] + 1, b[12][3] + 1, b[12][4] + 1, b[12][5] + 1);
    const std::vector<int> plainHead = {0, 2, 4, 1, 5, 3};
    CHECK(a[12] == plainHead, "plain lead head %d%d%d%d%d%d", a[12][0] + 1, a[12][1] + 1, a[12][2] + 1, a[12][3] + 1, a[12][4] + 1, a[12][5] + 1);
    CHECK(bob.mischiefTicks == 0, "conducting is not Mischief");
}

static void testCycleLoops() {
    for (int p = 0; p < ringing::kPresets; ++p)
        for (uint8_t cyc : {(uint8_t)1, (uint8_t)2, (uint8_t)4}) {
            const Run r = run(preset(p), kSeeds[0], bounds::kBars * kTicksPerBar, 0, cyc);
            const Tick len = cyc * kTicksPerBar;
            std::vector<std::string> per(bounds::kBars / cyc);
            for (const groove::Hit& h : r.hits) per[h.tick / len] += std::to_string(h.tick % len) + "." + std::to_string(h.channel) + ";";
            for (size_t i = 1; i < per.size(); ++i) CHECK(per[i] == per[0], "%s CYCLE %d: cycle %zu differs", name(p), cyc, i);
        }
    const Run m = run(preset(ringing::kEvensong), kSeeds[0], bounds::kBars * kTicksPerBar, 64, 2);
    std::string a, b;
    for (const groove::Hit& h : m.hits) {
        const std::string k = std::to_string(h.tick % (2 * kTicksPerBar)) + "." + std::to_string(h.channel) + ",";
        if (h.tick < 2 * kTicksPerBar) a += k;
        else if (h.tick < 4 * kTicksPerBar) b += k;
    }
    CHECK(a != b, "Mischief 64 with CYCLE 2: cycles identical");
}

static void testEnergy() {
    for (int p = 0; p < ringing::kPresets; ++p) {
        const Run r = run(preset(p), kSeeds[1], bounds::kBars * kTicksPerBar);
        for (int e = 0; e + 1 < cap::kRanks; ++e)
            for (const groove::Hit& h : r.hits)
                if (sounds(h.rank, (uint8_t)e)) CHECK(sounds(h.rank, (uint8_t)(e + 1)), "Energy %d hit missing at %d", e, e + 1);
        if (ringing::strikeTicks(preset(p)[ringing::kRate]) == (uint32_t)cap::kTicksPerStep && !ringing::gapTicks(preset(p)[ringing::kRate]))
            for (int b = 0; b < bounds::kBars; ++b) {
                int n = 0;
                for (const groove::Hit& h : r.hits) n += (int)(h.tick / kTicksPerBar) == b && h.rank == 0;
                CHECK(n >= bounds::kRank0PerBarMin, "%s bar %d: %d hits at rank 0", name(p), b, n);
            }
    }
}

// BELLS turned mid-course: the band stands and starts again in rounds on the next row; METHOD carries on from the row it finds.
static void testLiveKnobs() {
    uint8_t k[kKnobs];
    knobsFor(k, ringing::kBob, 8);
    Slot s;
    start(s, &ringing::kDesc, 1, k);
    TimedHit h[64];
    std::vector<int> chans;
    for (Tick t = 0; t < 16 * kTicksPerBar; ++t) {
        if (t == 5 * kTicksPerBar + 5) knobsFor(s.knobs, ringing::kBob, 5);
        if (t == 9 * kTicksPerBar + 5) knobsFor(s.knobs, ringing::kStedman, 5);
        const int n = worlds::tick(s, t, h, 64);
        for (int i = 0; i < n; ++i) chans.push_back(h[i].channel);
    }
    for (int c : chans) CHECK(c < 8, "channel %d", c);
    const auto& st = *reinterpret_cast<const ringing::State*>(s.state);
    CHECK(st.n == 5 && st.method == ringing::kStedman && st.w == 5, "latched %d bells, method %d", st.n, st.method);
}


// Demo deputy's addition (1): place taps. A lane on a place sounds exactly once a row at a fixed offset in the row, its value
// is the bell (0..BELLS-1), and over a plain course every working bell strikes in every working place.
static void testPlaceTaps() {
    for (const bounds::Course& c : bounds::kCourses) {
        uint8_t k[kKnobs];
        knobsFor(k, c.method, c.bells, 100, 127);
        const int w = ringing::working((uint8_t)c.method, (uint8_t)c.bells);
        const Run r = run(k, kSeeds[0], (Tick)c.rows * c.bells * cap::kTicksPerStep);
        CHECK((int)r.hits.size() == c.rows * c.bells, "places %d on %d: %zu hits", c.method, c.bells, r.hits.size());
        std::vector<uint32_t> seen(c.bells, 0);
        for (size_t i = 0; i < r.hits.size(); ++i) {
            const groove::Hit& h = r.hits[i];
            const int row = (int)(i / c.bells), place = (int)(i % c.bells);
            CHECK(h.channel == place, "places %d on %d: hit %zu on channel %d, place %d", c.method, c.bells, i, h.channel, place);
            CHECK((int)h.tick == (row * c.bells + place) * cap::kTicksPerStep, "places %d on %d: hit %zu off its offset", c.method, c.bells, i);
            CHECK(h.value < c.bells, "places: value %d", h.value);
            if (h.value < c.bells) seen[place] |= 1u << h.value;
        }
        for (int p = 0; p < w; ++p) CHECK(seen[p] == (1u << w) - 1, "method %d on %d: place %d heard only bells %x", c.method, c.bells, p, seen[p]);
    }
}

// Demo deputy's addition (2): rounds is an event: the row home to rounds reads TENSION 0 and PHASE 0 on the tick it starts.
static void testRoundsEvent() {
    for (const bounds::Course& c : bounds::kCourses) {
        uint8_t k[kKnobs];
        knobsFor(k, c.method, c.bells);
        Slot s;
        start(s, &ringing::kDesc, 1, k);
        TimedHit h[64];
        const Tick home = (Tick)c.rows * c.bells * cap::kTicksPerStep;   // the first strike of the rounds row
        bool moved = false;
        for (Tick t = 0; t <= home; ++t) {
            worlds::tick(s, t, h, 64);
            moved |= s.readings[1] > 0;
        }
        CHECK(moved && s.readings[0] == 0 && s.readings[1] == 0, "method %d on %d: home to rounds reads TENSION %u PHASE %u", c.method, c.bells,
              s.readings[0], s.readings[1]);
    }
}

// Every world: each named reading moves at least 15% of full scale over 8 bars in at least one preset.
static void testReadingsMove() {
    for (int i = 0; i < cap::kReadings; ++i) {
        int best = 0;
        for (int p = 0; p < ringing::kPresets; ++p) {
            Slot s;
            start(s, &ringing::kDesc, 1, preset(p));
            TimedHit h[64];
            int lo = 65535, hi = 0;
            for (Tick t = 0; t < 8 * kTicksPerBar; ++t) {
                worlds::tick(s, t, h, 64);
                lo = std::min(lo, (int)s.readings[i]);
                hi = std::max(hi, (int)s.readings[i]);
            }
            best = std::max(best, (hi - lo) * 100 / 65535);
        }
        CHECK(best >= bounds::kReadingMovePct, "reading %s moves only %d%% in 8 bars", ringing::kDesc.readingName[i], best);
        printf("  %-8s moves %d%% in 8 bars (best preset)\n", ringing::kDesc.readingName[i], best);
    }
}

static void testRegistry() {
    CHECK(find(core::unit::Ringing) == &ringing::kDesc, "registry row");
    CHECK(ringing::kDesc.stateBytes <= cap::kWorldBytes && ringing::kDesc.channels <= cap::kWorldChannels, "caps");
    CHECK(ringing::kDesc.face && ringing::kDesc.draw, "both drawings");
}

static void testFaces() {
    alignas(8) static uint8_t arena[65536];
    static uint16_t strip[gfx::kWidth * 16];
    gfx::Canvas c(arena, sizeof arena);
    Slot s;
    start(s, &ringing::kDesc, 3, preset(ringing::kWedding));
    s.mischief = 127;
    TimedHit h[64];
    for (Tick t = 0; t < 3 * kTicksPerBar + 7; ++t) worlds::tick(s, t, h, 64);
    int lit = 0;
    size_t used = 0;
    for (int garble = 0; garble < 3; ++garble) {
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (garble) {
            auto* st = reinterpret_cast<ringing::State*>(copy);
            if (garble == 1) { st->n = 200; st->w = 99; st->method = 77; st->change = 250; st->place = 90; st->lastCall = 9; }
            else memset(copy, 0xFF, sizeof copy);
            for (int p = 0; p < 8; ++p) st->leadHead[p] = (uint8_t)(200 + p);
        }
        c.begin(0);
        ringing::kDesc.draw(copy, c, WorldRect{40, 60, 200, 160}, 0xD070A8);
        FaceIn in{copy, s.knobs, {}, 0, 2, 0, 0xD070A8};
        in.readings[1] = 40000;
        ringing::kDesc.face(in, c, WorldRect{0, 0, (int16_t)gfx::kWidth, 540});
        CHECK(!c.overflowed(), "faces overflowed the arena");
        used = std::max(used, c.used());
        for (int y0 = 0; y0 < 540; y0 += 16) {
            c.raster(strip, y0, 16);
            for (int i = 0; i < gfx::kWidth * 16; ++i) lit += strip[i] != 0;
        }
    }
    CHECK(lit > 0, "the faces drew nothing");
    printf("  faces: %zu B of commands per frame (both)\n", used);
}

static uint64_t hashOf(const Hits& hs) {   // FNV-1a over every hit of a run
    uint64_t x = 1469598103934665603ull;
    auto mix = [&](uint32_t v) { for (int i = 0; i < 4; ++i) { x ^= (v >> (8 * i)) & 255; x *= 1099511628211ull; } };
    for (const groove::Hit& h : hs) { mix(h.tick); mix((uint32_t)h.channel << 24 | h.vel << 16 | h.value << 8 | h.rank); }
    return x;
}

static void testGoldens(const char* path) {
    std::string now;
    for (int p = 0; p < ringing::kPresets; ++p)
        for (uint8_t mischief : {(uint8_t)0, (uint8_t)48})
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, bounds::kBars * kTicksPerBar, mischief);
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

static void costPerTick() {   // the dearest: eight bells at 16th triplets, Mischief on, a heard hit every beat
    Slot s;
    start(s, &ringing::kDesc, 7, preset(ringing::kWedding));
    s.mischief = 127;
    TimedHit h[64];
    constexpr int kTicks = 64 * kTicksPerBar;
    std::vector<long long> ns(kTicks);
    long long total = 0;
    const WorldHit heard{0, 100, 64, 0};
    for (Tick t = 0; t < kTicks; ++t) {
        const bool hit = t % kTicksPerBeat == 0;
        const auto a = std::chrono::steady_clock::now();
        worlds::tick(s, t, h, 64, hit ? &heard : nullptr, hit);
        ns[t] = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count();
        total += ns[t];
    }
    std::sort(ns.begin(), ns.end());
    printf("  cost: Ringing (Wedding) host %lld ns/tick mean, p99 %lld ns, over %d ticks; state %u B\n", total / kTicks, ns[kTicks * 99 / 100], kTicks,
           ringing::kDesc.stateBytes);
}

int main() {
    std::string golden = __FILE__;
    golden = golden.substr(0, golden.find_last_of('/') + 1) + "golden/ringing_hits.golden";
    testKnobMaps();
    testCourses();
    testSpacing();
    testOnTheBar();
    testHitFields();
    testGroove();
    testSeedAndMischief();
    testConducting();
    testCycleLoops();
    testEnergy();
    testLiveKnobs();
    testPlaceTaps();
    testRoundsEvent();
    testReadingsMove();
    testRegistry();
    testFaces();
    testGoldens(golden.c_str());
    costPerTick();
    printf(g_fail ? "ringing: %d FAILED\n" : "ringing: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
