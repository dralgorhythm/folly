// Aftershock (S09): roll shapes inside AftershockBounds.h for every preset, the input bus through the host,
// "the same input hits always give the same rolls" (time invariance, seed independence at Mischief 0),
// exact CYCLE loops with a looping input, the Energy subset rule, the pulse limit, the QUANTIZE lookahead
// rule, the face on a garbled copy, hit goldens (every preset x 3 seeds x 16 bars, Mischief 0 and 48) and
// the host cost per tick. The same binary runs under WASM (node) against the same golden file.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "AftershockBounds.h"
#include "GrooveProxy.h"
#include "gfx/Canvas.h"
#include "worlds/Aftershock.h"
#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace worlds;
using groove::Hits;
constexpr uint32_t kSeeds[bounds::kSeeds] = {1, 0xC0FFEE, 20261219};

struct Shock { Tick tick; uint8_t vel; };
using Input = std::vector<Shock>;

struct Run {
    Hits hits;
    std::vector<uint16_t> tension;
    int mischiefTicks = 0;
    uint32_t dropped = 0;
};

static Run run(const uint8_t* knobs, uint32_t seed, int bars, const Input& in, uint8_t mischief = 0, uint8_t cycle = 0, bool shy = false) {
    Run r;
    Slot s;
    start(s, &aftershock::kDesc, seed, knobs);
    s.mischief = mischief;
    s.shyMischief = shy;
    setCycle(s, cycle);
    TimedHit h[64];
    size_t next = 0;
    for (Tick t = 0; t < (Tick)bars * kTicksPerBar; ++t) {
        WorldHit heard[4];
        uint8_t nh = 0;
        for (; next < in.size() && in[next].tick == t; ++next) heard[nh++] = WorldHit{0, in[next].vel, 64, 0};
        const int n = worlds::tick(s, t, h, 64, nh ? heard : nullptr, nh);
        for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        r.tension.push_back(s.readings[0]);
        r.mischiefTicks += s.mischiefFired;
    }
    r.dropped = s.dropped;
    return r;
}

static Input fixture(int bars) {   // a shock on the one of every bar, 127 and 100 alternating
    Input in;
    for (int b = 0; b < bars; ++b) in.push_back({(Tick)b * kTicksPerBar, (uint8_t)(b & 1 ? 100 : 127)});
    return in;
}

static const uint8_t* preset(int p) { return aftershock::kPreset[p].knobs; }
static const char* name(int p) { return aftershock::kPreset[p].name; }

// One roll from a single shock: the gaps between echoes (the first from the shock) and their velocities.
struct Roll { std::vector<int> gaps; std::vector<int> vel; Hits hits; };
static Roll roll(int p, Tick at = 0, uint8_t vel = 127) {
    const Run r = run(preset(p), kSeeds[0], bounds::kShapeBars + (int)(at / kTicksPerBar) + 1, {{at, vel}});
    Roll o;
    Tick last = at;
    for (const groove::Hit& h : r.hits) {
        o.gaps.push_back((int)(h.tick - last));
        o.vel.push_back(h.vel);
        last = h.tick;
        o.hits.push_back({h.tick - at, h.channel, h.vel, h.value, h.rank});
    }
    return o;
}

static void checkCommon(int p) {
    const Roll o = roll(p);
    CHECK(!o.hits.empty(), "%s: no echoes", name(p));
    if (o.hits.empty()) return;
    CHECK(o.hits[0].channel == 0 && o.hits[0].rank == 0, "%s: first echo on ch %d rank %d", name(p), o.hits[0].channel, o.hits[0].rank);
    int prev = 127 + 1;
    for (size_t i = 0; i < o.vel.size(); ++i) {
        CHECK(o.vel[i] < prev, "%s: echo %zu vel %d not under %d", name(p), i, o.vel[i], prev);
        prev = o.vel[i];
        const groove::Hit& h = o.hits[i];
        CHECK(h.channel == (i < 2 ? i : 2) && h.rank == (i < cap::kRanks ? i : cap::kRanks - 1), "%s: echo %zu on ch %d rank %d", name(p), i, h.channel, h.rank);
        CHECK(h.value == (i & 1 ? 127 : 0), "%s: echo %zu value %d (walls alternate)", name(p), i, h.value);
    }
    for (int ch = 0; ch < 3; ++ch) CHECK(groove::minSameChannelGap(o.hits, ch) >= bounds::kMinSameChannelGap, "%s ch %d gap", name(p), ch);
}

static std::string list(const std::vector<int>& v) {
    std::string s;
    for (int x : v) s += std::to_string(x) + " ";
    return s;
}

static void testShapes() {
    for (int p = 0; p < aftershock::kPresets; ++p) checkCommon(p);

    const Roll c = roll(aftershock::kCorridor);
    for (int g : c.gaps) CHECK(g == bounds::kCorridorGap, "Echo corridor gap %d", g);
    CHECK((int)c.gaps.size() >= bounds::kCorridorEchoesMin && (int)c.gaps.size() <= bounds::kCorridorEchoesMax, "Echo corridor: %zu echoes", c.gaps.size());
    printf("  Echo corridor  %2zu echoes  gaps %s\n", c.gaps.size(), list(c.gaps).c_str());

    const Roll s = roll(aftershock::kShuffle);
    CHECK((int)s.gaps.size() >= bounds::kShuffleEchoesMin, "Shuffle: %zu echoes", s.gaps.size());
    for (size_t i = 0; i + 1 < s.gaps.size(); i += 2) {
        const int lng = s.gaps[i], sht = s.gaps[i + 1];
        CHECK(abs(lng + sht - 2 * bounds::kShuffleWidth) <= bounds::kShufflePairTol, "Shuffle pair %d+%d", lng, sht);
        CHECK(abs(lng - 2 * sht) <= bounds::kShuffleRatioTol, "Shuffle long %d short %d", lng, sht);
    }
    printf("  Shuffle        %2zu echoes  gaps %s\n", s.gaps.size(), list(s.gaps).c_str());

    const Roll b = roll(aftershock::kBall);
    CHECK((int)b.gaps.size() >= bounds::kBallEchoesMin, "Dropped ball: %zu echoes", b.gaps.size());
    for (size_t i = 1; i < b.gaps.size(); ++i) CHECK(b.gaps[i] <= b.gaps[i - 1], "Dropped ball gap grew at %zu: %s", i, list(b.gaps).c_str());
    if (!b.hits.empty()) {
        CHECK(b.hits.back().tick < (Tick)bounds::kBallEndBars * kTicksPerBar, "Dropped ball ends at tick %u", b.hits.back().tick);
        CHECK(b.gaps.back() <= bounds::kBallLastGapMax && b.gaps.back() >= bounds::kMinSameChannelGap, "Dropped ball last gap %d", b.gaps.back());
    }
    printf("  Dropped ball   %2zu echoes  gaps %s\n", b.gaps.size(), list(b.gaps).c_str());

    const Roll q = roll(aftershock::kSeismic);
    CHECK((int)q.gaps.size() >= bounds::kSeismicEchoesMin, "Seismic: %zu echoes", q.gaps.size());
    for (size_t i = 1; i < q.gaps.size(); ++i) CHECK(q.gaps[i] >= q.gaps[i - 1], "Seismic gap shrank at %zu: %s", i, list(q.gaps).c_str());
    if (!q.gaps.empty()) CHECK(q.gaps.back() >= bounds::kSeismicGrowth * q.gaps.front(), "Seismic grew only %d -> %d", q.gaps.front(), q.gaps.back());
    const int b1 = groove::hitsIn(q.hits, 0, -1), b2 = groove::hitsIn(q.hits, 1, -1), b3 = groove::hitsIn(q.hits, 2, -1);
    CHECK(b1 >= 2 * b2 && b2 >= b3, "Seismic per bar %d %d %d", b1, b2, b3);
    printf("  Seismic        %2zu echoes  gaps %s (per bar %d %d %d)\n", q.gaps.size(), list(q.gaps).c_str(), b1, b2, b3);
}

// The same input hits always give the same rolls: wherever the shock falls, and whatever the seed.
static void testSameInputSameRoll() {
    for (int p = 0; p < aftershock::kPresets; ++p) {
        const Roll ref = roll(p);
        for (Tick at : {(Tick)7, (Tick)100, kTicksPerBar - 1, (Tick)1000}) {
            const Roll o = roll(p, at);
            bool same = o.hits.size() == ref.hits.size();
            for (size_t i = 0; same && i < o.hits.size(); ++i)
                same = o.hits[i].tick == ref.hits[i].tick && o.hits[i].vel == ref.hits[i].vel && o.hits[i].channel == ref.hits[i].channel &&
                       o.hits[i].value == ref.hits[i].value && o.hits[i].rank == ref.hits[i].rank;
            CHECK(same, "%s: a shock at tick %u rolls differently from one at 0", name(p), at);
        }
        const Input in = fixture(bounds::kBars);
        const Run a = run(preset(p), kSeeds[0], bounds::kBars, in), b = run(preset(p), kSeeds[2], bounds::kBars, in);
        CHECK(a.hits.size() == b.hits.size() && std::equal(a.hits.begin(), a.hits.end(), b.hits.begin(), [](const groove::Hit& x, const groove::Hit& y) {
                  return x.tick == y.tick && x.vel == y.vel && x.channel == y.channel;
              }), "%s: the seed changed the rolls at Mischief 0", name(p));
        // A quieter shock gives a quieter, no longer roll.
        const Roll soft = roll(p, 0, 64);
        CHECK(soft.hits.size() <= ref.hits.size() && !soft.hits.empty() && soft.hits[0].vel < ref.hits[0].vel, "%s: a softer shock", name(p));
    }
}

static void testSilence() {
    for (int p = 0; p < aftershock::kPresets; ++p) {
        const Run r = run(preset(p), kSeeds[1], bounds::kShapeBars, {}, 127);
        CHECK(r.hits.empty() && r.mischiefTicks == 0, "%s: %zu hits with nothing heard", name(p), r.hits.size());
        for (uint16_t t : r.tension) CHECK(t == 0, "%s: tension %u with nothing heard", name(p), t);
    }
}

static void testGroove() {
    for (int p = 0; p < aftershock::kPresets; ++p)
        for (uint32_t seed : kSeeds) {
            const Run r = run(preset(p), seed, bounds::kBars, fixture(bounds::kBars));
            CHECK(r.dropped == 0, "%s seed %u: the host dropped %u hits", name(p), seed, r.dropped);
            int lo = 1 << 30, hi = 0;
            for (int b = 1; b < bounds::kBars; ++b) {
                const int n = groove::hitsIn(r.hits, b, -1);
                lo = std::min(lo, n);
                hi = std::max(hi, n);
            }
            CHECK(lo >= bounds::kGrooveHitsMin && hi <= bounds::kGrooveHitsMax, "%s seed %u: %d..%d hits a bar", name(p), seed, lo, hi);
            if (seed == kSeeds[0]) printf("  %-14s fixture: %d..%d hits a bar\n", name(p), lo, hi);
        }
}

static void testMischiefNeverOutshouts() {
    for (int p = 0; p < aftershock::kPresets; ++p)
        for (uint8_t shockVel : {(uint8_t)127, (uint8_t)70})
            for (uint32_t seed : kSeeds)
                for (uint8_t m : {(uint8_t)48, (uint8_t)127}) {
                    // one roll per run, each from a shock at a different tick, so the transport-keyed draws differ
                    for (Tick at : {(Tick)0, (Tick)500, (Tick)1001}) {
                        const Input in = {{at, shockVel}};
                        const size_t base = run(preset(p), seed, 6 + (int)(at / kTicksPerBar), in).hits.size();
                        const Run r = run(preset(p), seed, 6 + (int)(at / kTicksPerBar), in, m);
                        for (const groove::Hit& h : r.hits) CHECK(h.vel <= shockVel, "%s seed %u Mischief %u: echo %u over shock %u", name(p), seed, m, h.vel, shockVel);
                        CHECK(r.hits.size() <= base * bounds::kMischiefHitsFactor, "%s seed %u Mischief %u: %zu hits vs %zu", name(p), seed, m, r.hits.size(), base);
                    }
                }
}

static void testEveryRollEnds() {
    for (int p = 0; p < aftershock::kPresets; ++p)
        for (uint8_t drift : {(uint8_t)0, (uint8_t)127})
            for (uint8_t absorb : {preset(p)[aftershock::kAbsorb], (uint8_t)0}) {
                uint8_t k[kKnobs];
                memcpy(k, preset(p), kKnobs);
                k[aftershock::kDrift] = drift;
                k[aftershock::kAbsorb] = absorb;
                const Run r = run(k, kSeeds[0], bounds::kRollEndBars + 4, {{0, 127}});
                const Tick last = r.hits.empty() ? 0 : r.hits.back().tick;
                CHECK(last < (Tick)bounds::kRollEndBars * kTicksPerBar, "%s DRIFT %u ABSORB %u: still rolling at tick %u", name(p), drift, absorb, last);
                CHECK(r.tension.back() == 0, "%s DRIFT %u ABSORB %u: tension after the horizon", name(p), drift, absorb);
            }
}

static void testDenseInput() {
    Input in;
    for (Tick t = 0; t < (Tick)bounds::kBars * kTicksPerBar; t += cap::kTicksPerStep) in.push_back({t, (uint8_t)(t % kTicksPerBeat ? 90 : 127)});
    for (int p = 0; p < aftershock::kPresets; ++p)
        for (uint8_t m : {(uint8_t)0, (uint8_t)64}) {
            const Run r = run(preset(p), kSeeds[1], bounds::kBars, in, m);
            CHECK(r.dropped == 0, "%s dense Mischief %u: the host dropped %u", name(p), m, r.dropped);
            int lo = 1 << 30, hi = 0;
            for (int b = 1; b < bounds::kBars; ++b) {
                const int n = groove::hitsIn(r.hits, b, -1);
                lo = std::min(lo, n);
                hi = std::max(hi, n);
            }
            CHECK(lo >= bounds::kDenseHitsMin && hi <= bounds::kDenseHitsMax, "%s dense Mischief %u: %d..%d hits a bar", name(p), m, lo, hi);
            for (int ch = 0; ch < aftershock::kDesc.channels; ++ch)
                CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kMinSameChannelGap, "%s dense Mischief %u ch %d gap %d", name(p), m, ch, groove::minSameChannelGap(r.hits, ch));
            if (!m) printf("  %-14s dense 16ths: %d..%d hits a bar\n", name(p), lo, hi);
        }
}

static void testTension() {
    for (int p = 0; p < aftershock::kPresets; ++p) {
        const Run r = run(preset(p), kSeeds[0], 8, {{0, 127}});
        CHECK(r.tension[0] > 0, "%s: tension %u on the shock's tick", name(p), r.tension[0]);
        CHECK(r.tension.back() == 0, "%s: tension %u after the roll ended", name(p), r.tension.back());
        if (!r.hits.empty()) CHECK(r.tension[r.hits.back().tick] < r.tension[r.hits.front().tick], "%s: tension did not fall", name(p));
    }
}

static void testCycleLoops() {
    const Input in = fixture(bounds::kBars);
    for (int p = 0; p < aftershock::kPresets; ++p)
        for (uint8_t cyc : {(uint8_t)1, (uint8_t)2, (uint8_t)4}) {
            const Run r = run(preset(p), kSeeds[0], bounds::kBars, in, 0, cyc);
            const Tick len = cyc * kTicksPerBar;
            std::vector<std::string> per(bounds::kBars / cyc);
            for (const groove::Hit& h : r.hits) per[h.tick / len] += std::to_string(h.tick % len) + "." + std::to_string(h.vel) + ";";
            // CYCLE 1 with a 2-bar input (127, 100) loops only the shock's velocity it hears, so compare like with like.
            const size_t step = cyc == 1 ? 2 : 1;
            for (size_t i = step; i < per.size(); ++i)
                CHECK(per[i] == per[i % step], "%s CYCLE %d: cycle %zu differs", name(p), cyc, i);
        }
    const Run m = run(preset(aftershock::kCorridor), kSeeds[0], bounds::kBars, in, 64, 2);
    CHECK(m.mischiefTicks > 0, "Mischief 64 never fired");
    std::string a, b;
    for (const groove::Hit& h : m.hits) {
        const std::string k = std::to_string(h.tick % (2 * kTicksPerBar)) + "." + std::to_string(h.vel) + ",";
        if (h.tick < 2 * kTicksPerBar) a += k;
        else if (h.tick < 4 * kTicksPerBar) b += k;
    }
    CHECK(a != b, "Mischief 64 with CYCLE 2: cycles identical");
}

static void testEnergySubset() {
    for (int p = 0; p < aftershock::kPresets; ++p) {
        const Run r = run(preset(p), kSeeds[1], bounds::kBars, fixture(bounds::kBars));
        int ranks[cap::kRanks] = {};
        for (const groove::Hit& h : r.hits) ranks[h.rank < cap::kRanks ? h.rank : cap::kRanks - 1]++;
        for (int e = 0; e + 1 < cap::kRanks; ++e)
            for (const groove::Hit& h : r.hits)
                if (sounds(h.rank, (uint8_t)e)) CHECK(sounds(h.rank, (uint8_t)(e + 1)), "Energy %d hit missing at %d", e, e + 1);
        for (int k = 0; k < cap::kRanks; ++k) CHECK(ranks[k] > 0, "%s: no hits of rank %d", name(p), k);
    }
}

// Four rolls live; a fifth shock takes over the quietest, and the others keep rolling untouched.
// Two rolls whose echoes land on one channel closer than kMinHitGap: the later is swallowed (testDenseInput).
static void testPulseLimit() {
    const uint8_t* k = preset(aftershock::kCorridor);
    // kMinHitGap apart, so no echo of one roll is swallowed by another's
    const Input four = {{0, 127}, {6, 110}, {12, 60}, {18, 90}};
    Input five = four;
    five.push_back({24, 120});
    const Run a = run(k, 0, 4, four), b = run(k, 0, 4, five);
    auto from = [](const Run& r, Tick shock) {   // echoes of the roll started at `shock` (corridor: on its 48-tick grid)
        std::vector<int> v;
        for (const groove::Hit& h : r.hits) if (h.tick % 48 == shock) v.push_back(h.vel);
        return v;
    };
    CHECK(from(b, 12).empty(), "the quietest roll was not taken over");
    CHECK(from(a, 0) == from(b, 0) && from(a, 6) == from(b, 6) && from(a, 18) == from(b, 18), "a takeover touched another roll");
    CHECK(!from(b, 24).empty() && from(b, 24).size() == roll(aftershock::kCorridor, 0, 120).hits.size(), "the fifth shock rolls in full");
}

// QUANTIZE never pulls a hit earlier than lead(q, grid): running a slot that far ahead is enough.
static void testLookahead() {
    for (Tick grid : {(Tick)12, (Tick)24, (Tick)48, (Tick)96})
        for (int q = 0; q <= 100; q += 5) {
            const Tick ld = lead((uint8_t)q, grid);
            CHECK(q || ld == 0, "lead with QUANTIZE off");
            for (Tick t = 1000; t < 1000 + 2 * grid; ++t) {
                const Tick qt = quantize(t, (uint8_t)q, grid);
                CHECK(qt + ld >= t, "grid %u q %d: tick %u pulled to %u, past lead %u", grid, q, t, qt, ld);
            }
        }
}

static void testRegistry() {
    CHECK(find(core::unit::Aftershock) == &aftershock::kDesc, "registry row");
    CHECK(aftershock::kDesc.stateBytes <= cap::kWorldBytes && aftershock::kDesc.channels <= cap::kWorldChannels, "caps");
    const core::UnitId kCommitted[] = {core::unit::Transport, core::unit::Fireflies, core::unit::Aftershock};
    for (core::UnitId id : kCommitted) CHECK(find(id) != nullptr, "committed world id %u missing", id);
}

static void testFace() {
    alignas(8) static uint8_t arena[49152];
    static uint16_t strip[gfx::kWidth * 16];
    gfx::Canvas c(arena, sizeof arena);
    Slot s;
    start(s, &aftershock::kDesc, 3, preset(aftershock::kShuffle));
    TimedHit h[64];
    const WorldHit shock[] = {{0, 127, 64, 0}, {0, 90, 64, 0}};
    for (Tick t = 0; t < kTicksPerBeat; ++t) worlds::tick(s, t, h, 64, t % 24 ? nullptr : shock, 2);
    const WorldRect area{300, 100, 360, 340};
    int lit = 0;
    for (int garble = 0; garble < 2; ++garble) {
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (garble) {
            auto* st = reinterpret_cast<aftershock::State*>(copy);
            memset(st->knobs, 255, sizeof st->knobs);
            st->p[0].wait = 60000;
            st->p[1].vel = 255;
        }
        c.begin(0);
        aftershock::kDesc.draw(copy, c, area, 0xFF8040);
        CHECK(!c.overflowed(), "face overflowed the arena");
        for (int y0 = area.y; y0 < area.y + area.h; y0 += 16) {
            c.raster(strip, y0, 16);
            for (int i = 0; i < gfx::kWidth * 16; ++i) lit += strip[i] != 0;
        }
    }
    CHECK(lit > 0, "the face drew nothing");
    printf("  face: %zu B of commands per frame\n", c.used());
    // the WORLD page's scene, of a real copy and a garbled one
    for (int garble = 0; garble < 2; ++garble) {
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (garble) memset(copy, 0xFF, sizeof(aftershock::State));
        FaceIn in{};
        in.st = copy;
        in.knobs = s.knobs;
        in.channel = kNoChannel;
        in.lane[0] = 0xC8602E;
        c.begin(0);
        aftershock::kDesc.face(in, c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
        CHECK(!c.overflowed(), "scene overflowed the arena");
        for (int y0 = 0; y0 < gfx::kHeight; y0 += 16) c.raster(strip, y0, 16);
        printf("  scene: %zu B of commands\n", c.used());
    }
}

// The path the page dots ahead of a ball is the one it takes: begun and bounced by hand, a roll lands on the ticks it is heard on, and ends with it.
static void testPathAhead() {
    for (int p = 0; p < aftershock::kPresets; ++p) {
        Slot s;
        start(s, &aftershock::kDesc, 3, preset(p));
        const auto& st = *reinterpret_cast<const aftershock::State*>(s.state);
        const WorldHit shock[] = {{0, 110, 64, 0}};
        TimedHit h[64];
        aftershock::Pulse b;
        aftershock::begin(b, preset(p), 110);
        Tick lands = b.wait;
        bool going = true;
        int heard = 0;
        for (Tick t = 0; t < aftershock::kMaxRollBars * kTicksPerBar; ++t) {
            const int n = worlds::tick(s, t, h, 64, t ? nullptr : shock, t ? 0 : 1);
            const uint32_t v = aftershock::echoVel(b, preset(p));
            const bool due = going && t == lands && v >= aftershock::kFloor;
            CHECK((n > 0) == due, "preset %d tick %d: %s", p, (int)t, n ? "heard, and the path lands elsewhere" : "the path lands, and nothing is heard");
            if (!due) continue;
            ++heard;
            CHECK(h[0].vel == v, "preset %d tick %d: vel %d, the path says %d", p, (int)t, h[0].vel, (int)v);
            b.age = (uint16_t)t;
            going = aftershock::bounce(b, preset(p), v, 0);
            lands += b.wait;
        }
        CHECK(heard > 3 && st.flared == 255, "preset %d: %d echoes, and no paw without Mischief", p, heard);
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
    const Input in = fixture(bounds::kBars);
    for (int p = 0; p < aftershock::kPresets; ++p)
        for (const char* as : {"0", "48", "48 as before"})   // (as before: WorldIn::shyMischief, what a song saved before 2026-12-22 plays; those lines never change)
            for (uint32_t seed : kSeeds) {
                const Run r = run(preset(p), seed, bounds::kBars, in, (uint8_t)atoi(as), 0, strchr(as, ' ') != nullptr);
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

static void costPerTick() {   // the worst case: four live rolls, Mischief on
    Slot s;
    start(s, &aftershock::kDesc, 7, preset(aftershock::kSeismic));
    s.mischief = 64;
    TimedHit h[64];
    constexpr int kTicks = 64 * kTicksPerBar;
    std::vector<long long> ns(kTicks);
    long long total = 0;
    const WorldHit shock{0, 127, 64, 0};
    for (Tick t = 0; t < kTicks; ++t) {
        const bool hit = t % kTicksPerBeat == 0;
        const auto a = std::chrono::steady_clock::now();
        worlds::tick(s, t, h, 64, hit ? &shock : nullptr, hit);
        ns[t] = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count();
        total += ns[t];
    }
    std::sort(ns.begin(), ns.end());
    printf("  cost: Aftershock (4 rolls) host %lld ns/tick mean, p99 %lld ns, over %d ticks; state %u B\n", total / kTicks, ns[kTicks * 99 / 100], kTicks,
           aftershock::kDesc.stateBytes);
}

int main() {
    std::string golden = __FILE__;
    golden = golden.substr(0, golden.find_last_of('/') + 1) + "golden/aftershock_hits.golden";
    testShapes();
    testSameInputSameRoll();
    testSilence();
    testGroove();
    testTension();
    testMischiefNeverOutshouts();
    testEveryRollEnds();
    testDenseInput();
    testCycleLoops();
    testEnergySubset();
    testPulseLimit();
    testLookahead();
    testRegistry();
    testFace();
    testPathAhead();
    testGoldens(golden.c_str());
    costPerTick();
    printf(g_fail ? "aftershock: %d FAILED\n" : "aftershock: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
