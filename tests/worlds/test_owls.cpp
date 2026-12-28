// OWLS: the turn's rules; every stop of every knob is heard and seen by at least OwlsBounds.h, on six kinds of lane;
// what every World must hold.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "GrooveProxy.h"
#include "OwlsBounds.h"
#include "gfx/Backdrop.h"
#include "gfx/Canvas.h"
#include "worlds/Owls.h"
#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) \
    do { \
        if (!(c)) { \
            ++g_fail; \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

using namespace worlds;
using namespace worlds::owls;
using groove::Hits;

namespace {
constexpr uint32_t kSeed[bounds::kSeeds] = {1, 0xC0FFEE, 20261223};
constexpr int kStep = cap::kTicksPerStep, kBar = (int)kTicksPerBar, kFull = 127, kHalfMischief = 64;

struct Said {
    Tick tick;
    uint8_t vel;
};
using Input = std::vector<Said>;
struct Pat {
    int step, vel;
};

Input loop(std::initializer_list<Pat> pat, int length = kBar, int bars = bounds::kBars) {
    Input in;
    for (int at = 0; at < bars * kBar; at += length)
        for (const Pat& p : pat)
            if (at + p.step * kStep < bars * kBar) in.push_back({(Tick)(at + p.step * kStep), (uint8_t)p.vel});
    return in;
}
Input everyStep(int vel) {
    Input in;
    for (int s = 0; s < bounds::kBars * kBar / kStep; ++s) in.push_back({(Tick)(s * kStep), (uint8_t)vel});
    return in;
}

struct Lane {
    const char* name;
    Input in;
};
const std::vector<Lane>& lanes() {   // hats last: the one that leaves no gaps
    static const std::vector<Lane> all = {
        {"kick", loop({{0, 110}, {4, 110}, {8, 110}, {12, 110}})},
        {"snare", loop({{4, 110}, {12, 110}})},
        {"five steps", loop({{0, 110}, {3, 70}}, 5 * kStep)},
        {"tune", loop({{0, 118}, {3, 70}, {6, 104}, {8, 62}, {10, 84}})},
        {"one phrase",
         [] {
             Input in;
             for (const Pat& p : {Pat{16, 120}, {19, 70}, {22, 105}, {24, 60}, {26, 80}})
                 in.push_back({(Tick)(p.step * kStep), (uint8_t)p.vel});
             return in;
         }()},
        {"hats", everyStep(90)},
    };
    return all;
}

struct Run {
    Hits hits;
    std::vector<uint16_t> reading[3];
    std::vector<uint8_t> phase;
    int mischief = 0;
    uint32_t dropped = 0;
};

Run run(const uint8_t* knobs, const Input& in, uint32_t seed = kSeed[0], uint8_t mischief = 0, uint8_t cycle = 0,
        int bars = bounds::kBars) {
    Run r;
    Slot s;
    start(s, &owls::kDesc, seed, knobs);
    s.mischief = mischief;
    setCycle(s, cycle);
    TimedHit h[64];
    size_t next = 0;
    for (Tick t = 0; t < (Tick)(bars * kBar); ++t) {
        WorldHit heard[4];
        uint8_t nh = 0;
        for (; next < in.size() && in[next].tick == t; ++next) heard[nh++] = WorldHit{0, in[next].vel, 64, 0};
        const int n = worlds::tick(s, t, h, 64, nh ? heard : nullptr, nh);
        for (int i = 0; i < n; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
        for (int i = 0; i < 3; ++i) r.reading[i].push_back(s.readings[i]);
        r.phase.push_back(reinterpret_cast<const State*>(s.state)->phase);
        r.mischief += s.mischiefFired;
    }
    r.dropped = s.dropped;
    return r;
}

struct Set {
    int turn = 1, wait = 0, manners = kFair, awake = 1;
};   // stops; a new slot's
struct Knobs {
    uint8_t v[kKnobs];
};
Knobs knobsOf(const Set& s) {
    Knobs k;
    const int at[kKnobs] = {s.turn, s.wait, s.manners, s.awake};
    for (int i = 0; i < kKnobs; ++i) k.v[i] = (uint8_t)((at[i] * 256 + 128) / (2 * stopsOf(i)));
    return k;
}
Run runAt(const Set& s, const Input& in, uint8_t mischief = 0) { return run(knobsOf(s).v, in, kSeed[0], mischief); }

int changed(const Hits& a, const Hits& b) {   // percent
    std::map<std::pair<uint32_t, int>, int> A, B;
    for (const groove::Hit& h : a) A[{h.tick, h.channel}] = h.vel;
    for (const groove::Hit& h : b) B[{h.tick, h.channel}] = h.vel;
    int same = 0, either = (int)B.size();
    for (const auto& x : A) {
        const auto y = B.find(x.first);
        either += y == B.end();
        same += y != B.end() && abs(x.second - y->second) * 100 < bounds::kLoudApart * std::max(x.second, y->second);
    }
    return either ? (100 * (either - same) + either / 2) / either : 0;
}

// (tick, vel) of each hit of one owl after `call`
std::vector<Pat> owlSays(int owl, const Input& call, Set s = {1, 0, kFair, 3}) {
    std::vector<Pat> o;
    for (const groove::Hit& h : run(knobsOf(s).v, call, kSeed[0], 0, 0, 4).hits)
        if (h.channel == owl) o.push_back({(int)h.tick, h.vel});
    return o;
}
void expect(const char* what, const std::vector<Pat>& got, std::initializer_list<Pat> want) {
    bool same = got.size() == want.size();
    size_t i = 0;
    for (const Pat& w : want) {
        same = same && got[i].step == w.step && got[i].vel == w.vel;
        ++i;
    }
    std::string s;
    for (const Pat& p : got) s += " " + std::to_string(p.step) + ":" + std::to_string(p.vel);
    CHECK(same, "%s sang%s", what, s.c_str());
}

void testTheFourWays() {
    const Input call = {{0, 120}, {(Tick)(3 * kStep), 70}, {(Tick)(6 * kStep), 104}};
    const int turn = 2 * (int)kTicksPerBeat;
    expect("BARN", owlSays(kBarn, call), {{turn + kStep, 104}, {turn + 4 * kStep, 70}, {turn + 7 * kStep, 120}});
    expect("LONG EAR", owlSays(kLongEar, call), {{turn, 120}, {turn + 6 * kStep, 70}});
    expect("TAWNY", owlSays(kTawny, call), {{turn, 120}, {turn + 3 * kStep, 70}, {turn + 6 * kStep, 104}});
    expect("LITTLE", owlSays(kLittle, call), {{turn, 120}, {turn + kStep / 2, 120}});
    expect("TAWNY, a 16th apart", owlSays(kTawny, call, {1, 1, kFair, 3}),
           {{turn + 3 * kStep, 120}, {turn + 6 * kStep, 70}, {turn + 9 * kStep, 104}});
    expect("TAWNY, rowdy", owlSays(kTawny, call, {1, 0, kRowdy, 3}),
           {{turn, 127},
            {turn + 3 * kStep, 87},
            {turn + 6 * kStep, 127},
            {2 * turn, 127},
            {2 * turn + 3 * kStep, 87},
            {2 * turn + 6 * kStep, 127}});
    CHECK(owlSays(kTawny, {{(Tick)(2 * kBar - kStep / 2), 100}}).front().step == 2 * kBar + turn,
          "a hit a little early opens its beat's turn");
    CHECK(owlSays(kTawny, {{(Tick)(2 * kBar + 2 * kStep), 100}}).front().step == 2 * kBar + turn + 2 * kStep,
          "a late hit keeps its place in the turn");
}

void testYourTurnThenTheirs() {
    for (int turn = 0; turn < stopsOf(kTurn); ++turn) {
        const Run r = run(knobsOf({turn, 0, kFair, 3}).v, loop({{0, 110}, {3, 80}}, 4 * turnTicks(turn)));
        for (const groove::Hit& h : r.hits)
            CHECK(h.tick % (Tick)(4 * turnTicks(turn)) >= (Tick)turnTicks(turn), "TURN %d: an owl sang over you at %u",
                  turn, h.tick);
        CHECK(!r.hits.empty(), "TURN %d: silent", turn);
    }
    const Run none = run(kPreset[kParliament].knobs, {}, kSeed[1], kFull);
    CHECK(none.hits.empty() && !none.mischief, "%zu hits with nothing heard", none.hits.size());
}

void testManners() {
    const Input kick = lanes()[0].in;
    std::vector<bool> spoken(bounds::kBars * kBar + kStep);
    for (const Said& s : kick)
        for (int i = 0; i < kStep; ++i) spoken[s.tick + (Tick)i] = true;
    const Hits fair = runAt({1, 0, kFair, 1}, kick).hits, polite = runAt({1, 0, kPolite, 3}, kick).hits;
    for (const groove::Hit& h : fair) CHECK(!spoken[h.tick], "FAIR: an owl on top of you at %u", h.tick);
    for (size_t i = 0; i < polite.size(); ++i) {
        CHECK(polite[i].vel == 110 / 2, "POLITE: strength %d", polite[i].vel);
        CHECK(!i || polite[i].tick != polite[i - 1].tick, "POLITE: two at once at %u", polite[i].tick);
    }
}

void testEveryStopIsHeard() {
    for (int k = 0; k < kKnobs; ++k) {
        int least = 100, hats = 100;
        for (int stop = 0; stop + 1 < stopsOf(k); ++stop)
            for (const Lane& l : lanes()) {
                Set a, b;
                int* const at[kKnobs] = {&a.turn, &a.wait, &a.manners, &a.awake};
                int* const to[kKnobs] = {&b.turn, &b.wait, &b.manners, &b.awake};
                *at[k] = stop;
                *to[k] = stop + 1;
                const int c = changed(runAt(a, l.in).hits, runAt(b, l.in).hits),
                          want = &l == &lanes().back() ? bounds::kHeard[k].hats : bounds::kHeard[k].lanes;
                CHECK(c >= want, "%s, stop %d to %d over %s: only %d%% of the hits change, not %d",
                      owls::kDesc.knob[k].name, stop + 1, stop + 2, l.name, c, want);
                int& m = &l == &lanes().back() ? hats : least;
                m = std::min(m, c);
            }
        printf("  %-8s least change of a stop: %d%% of the hits, %d%% on hats\n", owls::kDesc.knob[k].name, least,
               hats);
    }
    int all = 0;
    for (const Lane& l : lanes())
        for (int t = 0; t < stopsOf(kTurn); ++t)
            for (int w = 0; w < stopsOf(kWait); ++w)
                for (int m = 0; m < stopsOf(kManners); ++m)
                    for (int n = 0; n < kChannels; ++n, ++all) {
                        const Run r = runAt({t, w, m, n}, l.in);
                        int sang[kChannels] = {};
                        for (const groove::Hit& h : r.hits) ++sang[h.channel];
                        for (int o = 0; o < kChannels; ++o)
                            CHECK((sang[o] > 0) == (o <= n), "%s: turn %d wait %d manners %d, %d awake: owl %d sang %d",
                                  l.name, t, w, m, n + 1, o, sang[o]);
                    }
    printf("  %d settings, and every owl awake sings in each\n", all);
}

void testMischief() {
    const Input tune = lanes()[3].in;
    const Set s = {1, 0, kFair, 2};
    const Hits none = runAt(s, tune).hits, some = runAt(s, tune, kHalfMischief).hits;
    const Run full = runAt(s, tune, kFull);
    CHECK(full.mischief > 0 && !runAt(s, tune).mischief, "MISCHIEF says when it acted");
    CHECK(changed(none, some) >= 15 && changed(none, full.hits) >= 30, "MISCHIEF changes %d%%, %d%%",
          changed(none, some), changed(none, full.hits));
}

void testPresets() {
    for (int p = 0; p < kPresets; ++p)
        for (const Lane& l : lanes())
            for (uint8_t m : {(uint8_t)0, (uint8_t)kFull}) {
                const Run r = run(kPreset[p].knobs, l.in, kSeed[1], m);
                CHECK(!r.dropped, "%s over %s: the host dropped %u", kPreset[p].name, l.name, r.dropped);
                int most = 0;
                for (int b = 1; b < bounds::kBars; ++b) most = std::max(most, groove::hitsIn(r.hits, b, -1));
                CHECK(most <= bounds::kGrooveHitsMax, "%s over %s: %d hits in a bar", kPreset[p].name, l.name, most);
                for (int ch = 0; ch < kChannels; ++ch)
                    CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kMinSameChannelGap, "%s over %s ch %d",
                          kPreset[p].name, l.name, ch);
                if (l.in.back().tick > (Tick)((bounds::kBars - 2) * kBar)) {
                    const int quiet = groove::longestSilence(r.hits, (Tick)(4 * kBar), (Tick)(bounds::kBars * kBar));
                    CHECK(quiet <= bounds::kSilentBarsMax * kBar, "%s over %s: silent for %d ticks", kPreset[p].name,
                          l.name, quiet);
                }
                if (!m) printf("  %-13s over %-10s at most %2d hits a bar\n", kPreset[p].name, l.name, most);
            }
}

void testReadings() {
    const Run r = run(kPreset[kParliament].knobs, lanes()[3].in);
    for (int i = 0; i < 3; ++i) {
        const auto e = std::minmax_element(r.reading[i].begin(), r.reading[i].end());
        CHECK(*e.second - *e.first > 65535 * 15 / 100, "reading %s moves only %d", owls::kDesc.readingName[i],
              *e.second - *e.first);
    }
    const auto& tension = r.reading[0];
    const int turn = 2 * kBar;
    CHECK(tension[(size_t)turn - 1] > tension[(size_t)turn / 2] &&
              tension[(size_t)turn + 1] > tension[(size_t)turn * 3 / 2],
          "TENSION peaks where the turn changes hands");
    for (uint16_t t : run(kPreset[0].knobs, {}).reading[0]) CHECK(!t, "TENSION with nothing heard");
}

void testCycleLoops() {
    for (int p = 0; p < kPresets; ++p)
        for (uint8_t cycle : {(uint8_t)1, (uint8_t)2, (uint8_t)4}) {
            const Run r = run(kPreset[p].knobs, lanes()[3].in, kSeed[0], 0, cycle);
            std::vector<std::string> per((size_t)(bounds::kBars / cycle));
            for (const groove::Hit& h : r.hits)
                per[h.tick / (Tick)(cycle * kBar)] += std::to_string(h.tick % (Tick)(cycle * kBar)) + "." +
                    std::to_string(h.channel) + "." + std::to_string(h.vel) + ";";
            for (size_t i = 1; i < per.size(); ++i)
                CHECK(per[i] == per[0], "%s CYCLE %d: round %zu differs", kPreset[p].name, cycle, i + 1);
        }
}

void testRanks() {
    int ranks[cap::kRanks] = {};
    const Run r = run(kPreset[kParliament].knobs, loop({{0, 118}, {3, 70}, {6, 40}}));
    for (const groove::Hit& h : r.hits) {
        ++ranks[h.rank];
        CHECK((h.rank == 0) == (h.value == 118), "the strongest is rank 0: %d is %d", h.value, h.rank);
    }
    for (int k = 0; k < 3; ++k) CHECK(ranks[k] > 0, "no hits of rank %d", k);
}

// The ages wrap in hours of silence.
void testLongAndRestless() {
    Slot s;
    start(s, &owls::kDesc, 1, kPreset[kQuickWits].knobs);
    TimedHit h[64];
    const WorldHit one{0, 100, 64, 0};
    constexpr Tick kHours = 70000 * (Tick)kStep;
    int sang = 0;
    for (Tick t = 0; t < kHours; ++t)
        sang += worlds::tick(s, t, h, 64, t == 0 || t == kHours - 2 * kTicksPerBar ? &one : nullptr,
                             t == 0 || t == kHours - 2 * kTicksPerBar) > 0;
    CHECK(sang == 6, "after hours of silence: %d moments sung, not 6", sang);
    for (Tick t = 0; t < 64 * kTicksPerBar; ++t) {
        for (int k = 0; k < kKnobs; ++k) s.knobs[k] = (uint8_t)((t * (Tick)(7 + 6 * k)) >> 3 & 127);
        const int n = worlds::tick(s, kHours + t, h, 64, t % 24 == 0 ? &one : nullptr, t % 24 == 0);
        for (int i = 0; i < n; ++i)
            CHECK(h[i].channel < kChannels && h[i].vel >= 1 && h[i].vel <= 127, "a hit out of range");
    }
    CHECK(!s.dropped, "dropped %u", s.dropped);
}

void testFace() {
    alignas(8) static uint8_t arena[49152];
    static uint16_t strip[gfx::kWidth * 16];
    gfx::Canvas c(arena, sizeof arena);
    Slot s;
    start(s, &owls::kDesc, 3, kPreset[kParliament].knobs);
    TimedHit h[64];
    const WorldHit one{0, 120, 64, 0};
    for (Tick t = 0; t < 5 * kTicksPerBar; ++t) worlds::tick(s, t, h, 64, t % 72 ? nullptr : &one, t % 72 == 0);
    int lit = 0;
    for (int fill : {-1, 0x55, 0xFF}) {   // garbled copies too
        uint8_t copy[cap::kWorldBytes];
        memcpy(copy, s.state, sizeof copy);
        if (fill >= 0) memset(copy, fill, sizeof copy);
        FaceIn in{};
        in.st = copy;
        in.knobs = s.knobs;
        in.channel = fill < 0 ? 0 : kNoChannel;
        in.lane[0] = 0xC8602E;
        c.begin(0);
        owls::kDesc.face(in, c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
        CHECK(!c.overflowed(), "the face overflowed the arena");
        for (int y0 = 0; y0 + 16 <= gfx::kHeight; y0 += 16) {
            c.raster(strip, y0, 16);
            for (uint16_t p : strip) lit += p != 0;
        }
    }
    CHECK(lit > 0, "the face drew nothing");
}

const gfx::Backdrop* baked(const char* file) {
    static std::map<std::string, std::pair<std::vector<uint8_t>, gfx::Backdrop>> all;
    auto& b = all[file];
    if (b.first.empty()) {
        const std::string here = __FILE__;
        std::ifstream f(here.substr(0, here.find_last_of('/') + 1) + "../board/backdrops/" + file, std::ios::binary);
        b.first.assign(std::istreambuf_iterator<char>(f), {});
        CHECK(gfx::Backdrop::parse(b.first.data(), b.first.size(), b.second), "%s does not load", file);
    }
    return &b.second;
}

// Before anybody has spoken, between the rows of knobs
void testEveryStopIsSeen() {
    alignas(8) static uint8_t arena[49152];
    constexpr int kArt = gfx::Canvas::kPageArt, kTop = 32 * kArt, kFoot = 148 * kArt, kRows = 20;
    gfx::Canvas c(arena, sizeof arena);
    const auto page = [&](const Set& set) {
        const Knobs k = knobsOf(set);
        Slot s;
        start(s, &owls::kDesc, 1, k.v);
        FaceIn in{};
        in.st = s.state;
        in.knobs = k.v;
        in.channel = 0;
        in.still = baked("owls.nbd");
        in.cast = baked("owls_cast.nbd");
        in.hears = 0xd9773f;
        for (uint32_t& l : in.lane) l = 0xd05080;
        memcpy(in.part, in.lane, sizeof in.part);
        c.begin(*in.still);
        owls::kDesc.face(in, c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
        CHECK(!c.overflowed(), "the page overflowed the arena");
        std::vector<uint16_t> px((size_t)gfx::kWidth * gfx::kHeight);
        for (int y = 0; y < gfx::kHeight; y += kRows) c.raster(&px[(size_t)y * gfx::kWidth], y, kRows);
        return px;
    };
    for (int k = 0; k < kKnobs; ++k)
        for (int awake : {(int)kLittle, 1}) {
            const int want = awake == 1 ? bounds::kSeen[k].two : bounds::kSeen[k].four;
            int least = 1 << 30;
            for (int stop = 0; stop + 1 < stopsOf(k); ++stop) {
                Set a = {1, 0, kFair, awake}, b = a;
                int* const at[kKnobs] = {&a.turn, &a.wait, &a.manners, &a.awake};
                int* const to[kKnobs] = {&b.turn, &b.wait, &b.manners, &b.awake};
                *at[k] = stop;
                *to[k] = stop + 1;
                const std::vector<uint16_t> was = page(a), now = page(b);
                int moved = 0;
                for (int y = kTop + 1; y < kFoot; y += kArt)
                    for (int x = 1; x < gfx::kWidth; x += kArt)
                        moved += was[(size_t)(y * gfx::kWidth + x)] != now[(size_t)(y * gfx::kWidth + x)];
                CHECK(moved >= want, "%s, stop %d to %d, %d awake, moves %d art pixels of the page, not %d",
                      owls::kDesc.knob[k].name, stop + 1, stop + 2, awake + 1, moved, want);
                least = std::min(least, moved);
            }
            printf("  %-8s least a stop moves on the page, %d awake: %d art pixels\n", owls::kDesc.knob[k].name,
                   awake + 1, least);
        }
}

void testWhySilent() {
    const auto why = [](const Set& s, uint8_t ch, uint8_t cycle) {
        const char* w = owls::kDesc.why(knobsOf(s).v, ch, cycle);
        return std::string(w ? w : "");
    };
    CHECK(why({1, 0, kFair, 1}, kTawny, 0) == "ASLEEP: AWAKE 3" && why({1, 0, kFair, 1}, kLongEar, 1).empty() &&
              why({}, kNoChannel, 0).empty(),
          "a sleeping owl says which AWAKE wakes it");
    int silent = 0;
    for (uint8_t cycle = 0; cycle <= cap::kGroundBars; ++cycle)
        for (int t = 0; t < stopsOf(kTurn); ++t)
            for (int w = 0; w < stopsOf(kWait); ++w)
                for (int m = 0; m < stopsOf(kManners); ++m)
                    for (int n = 0; n < kChannels; ++n) {
                        const Set s = {t, w, m, n};
                        int sang[kChannels] = {};
                        for (const Lane& l : lanes())
                            for (const groove::Hit& h : run(knobsOf(s).v, l.in, kSeed[0], 0, cycle).hits)
                                ++sang[h.channel];
                        for (uint8_t o = 0; o < kChannels; ++o) {
                            CHECK(
                                !sang[o] == !why(s, o, cycle).empty(),
                                "CYCLE %d, turn %d wait %d manners %d, %d awake: owl %d sang %d, and the title says \"%s\"",
                                cycle, t, w, m, n + 1, o, sang[o], why(s, o, cycle).c_str());
                            silent += !sang[o];
                        }
                    }
    printf("  %d silences, each with its reason in the title\n", silent);
    CHECK(!why({2, 0, kFair, 1}, kBarn, 1).empty() && why({2, 0, kFair, 1}, kBarn, 2).empty() &&
              !why({3, 0, kFair, 1}, kBarn, 2).empty(),
          "a CYCLE that ends with your turn says so");
}

uint64_t hashOf(const Hits& hs) {   // FNV-1a over every hit of a run
    uint64_t x = 1469598103934665603ull;
    auto mix = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            x ^= (v >> (8 * i)) & 255;
            x *= 1099511628211ull;
        }
    };
    for (const groove::Hit& h : hs) {
        mix(h.tick);
        mix((uint32_t)h.channel << 24 | (uint32_t)h.vel << 16 | (uint32_t)h.value << 8 | h.rank);
    }
    return x;
}

void testGoldens(const std::string& path) {
    std::string now;
    for (int p = 0; p < kPresets; ++p)
        for (uint8_t m : {(uint8_t)0, (uint8_t)48})
            for (uint32_t seed : kSeed) {
                const Run r = run(kPreset[p].knobs, lanes()[3].in, seed, m);
                char line[128];
                snprintf(line, sizeof line, "%s|%d|%u|%zu|%016llx\n", kPreset[p].name, m, seed, r.hits.size(),
                         (unsigned long long)hashOf(r.hits));
                now += line;
            }
    if (getenv("DBOY_UPDATE_GOLDEN")) {
        FILE* f = fopen(path.c_str(), "wb");
        CHECK(f, "cannot write %s", path.c_str());
        if (f) {
            fputs(now.c_str(), f);
            fclose(f);
        }
        return;
    }
    std::string want;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        char b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)) > 0) want.append(b, n);
        fclose(f);
    }
    CHECK(now == want, "hit goldens differ from %s; got:\n%s", path.c_str(), now.c_str());
}
}   // namespace

int main() {
    CHECK(find(core::unit::Owls) == &owls::kDesc, "registry row");
    testTheFourWays();
    testYourTurnThenTheirs();
    testManners();
    testEveryStopIsHeard();
    testMischief();
    testPresets();
    testReadings();
    testCycleLoops();
    testRanks();
    testLongAndRestless();
    testFace();
    testEveryStopIsSeen();
    testWhySilent();
    const std::string here = __FILE__;
    testGoldens(here.substr(0, here.find_last_of('/') + 1) + "golden/owls_hits.golden");
    printf(g_fail ? "owls: %d FAILED\n" : "owls: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
