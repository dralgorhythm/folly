// PAWNSHOP: what it buys and when it plays it, interest, the calling in, playing that pays; every stop of every knob is
// heard by at least PawnshopBounds.h; what every World must hold.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../core/Check.h"
#include "GrooveProxy.h"
#include "HitGolden.h"
#include "PawnshopBounds.h"
#include "gfx/Canvas.h"
#include "worlds/Pawnshop.h"
#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

using namespace worlds;
using namespace worlds::pawnshop;
using groove::Hits;

namespace {
constexpr uint32_t kSeed[bounds::kSeeds] = {1, 0xC0FFEE, 20261229};
constexpr int kStep = cap::kTicksPerStep, kBar = (int)kTicksPerBar, kSteps = cap::kStepsPerBar;
constexpr int kTold = 5;   // ticks from a sound's start until it is judged

struct Sound {
    int step, row, vel;
};
using Bar = std::vector<Sound>;
// a beatbox bar and a guitar's
const Bar kBeat = {{0, 0, 120}, {3, 2, 50},   {4, 1, 110},  {6, 2, 70},
                   {7, 0, 70},  {10, 0, 100}, {12, 1, 110}, {14, 2, 70}};
const Bar kChops = {{0, 0, 96}, {2, 1, 64}, {5, 1, 88}, {8, 0, 80}, {9, 2, 72}, {11, 2, 99}, {14, 1, 90}, {15, 2, 60}};
const Bar kSix = {{1, 0, 100}, {3, 1, 100}, {5, 2, 100}, {9, 0, 90}, {11, 1, 90}, {13, 2, 90}};

struct Take {
    const char* name;
    const Bar* bars[2];
    int plays, rests;   // bars, over and over; rests 0: never stops, plays 0: once
    int once;
};
const Take kTakes[] = {
    {"four bars, then nothing", {&kBeat, &kBeat}, 0, 0, 4},  {"two on, two off", {&kBeat, &kChops}, 2, 2, 0},
    {"one bar of chops", {&kChops, &kChops}, 0, 0, 1},       {"never stops", {&kChops, &kBeat}, 1, 0, 0},
    {"eight bars of two kinds", {&kBeat, &kChops}, 0, 0, 8},
};
bool playsIn(const Take& t, int bar) { return t.once ? bar < t.once : bar % (t.plays + t.rests) < t.plays; }

struct Run {
    Hits hits;
    std::vector<uint16_t> reading[3];
    std::vector<std::vector<int>> owes;   // a bar: the strikes of each thing that is there
    std::map<int, std::pair<int, int>> named;   // name: its row and step
    int mischief = 0, dead = 0;
    uint32_t dropped = 0;
    int perBar(int bar, int ch = kAll) const { return groove::hitsIn(hits, bar, ch); }
};
struct How {
    uint32_t seed = kSeed[0];
    uint8_t mischief = 0, cycle = 0;
    int bars = bounds::kBars;
    int kept = 60;   // sounds the strip still holds
};
Run run(const uint8_t* knobs, const Take& take, How how = {}) {
    Run r;
    Slot s;
    start(s, &pawnshop::kDesc, how.seed, knobs);
    s.mischief = how.mischief;
    setCycle(s, how.cycle);
    TimedHit h[64];
    int told = 0;
    for (Tick t = 0; t < (Tick)(how.bars * kBar); ++t) {
        const int bar = (int)(t / kTicksPerBar);
        WorldHit heard[4];
        uint8_t ago[4], n = 0;
        if (playsIn(take, bar))
            for (const Sound& x : *take.bars[bar & 1])
                if ((int)(t % kTicksPerBar) == x.step * kStep + kTold) {
                    const int name = told++ % kNames + 1;
                    r.named[name] = {x.row, x.step};
                    ago[n] = kTold;
                    heard[n++] = WorldHit{(uint8_t)x.row, (uint8_t)x.vel, (uint8_t)name, 0};
                }
        s.oldest = (uint8_t)(!told ? kNoneLeft : told <= how.kept ? 1 : (told - how.kept) % kNames + 1);
        const int out = worlds::tick(s, t, h, 64, n ? heard : nullptr, n, ago);
        for (int i = 0; i < out; ++i) {
            r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
            r.dead += !alive(h[i].value, s.oldest);
        }
        for (int i = 0; i < 3; ++i) r.reading[i].push_back(s.readings[i]);
        r.mischief += s.mischiefFired;
        if (t % kTicksPerBar == kTicksPerBar - 1) {
            const State& st = *reinterpret_cast<const State*>(s.state);
            std::vector<int> o;
            for (int row = 0; row < kRows; ++row)
                for (int i = 0; i < kOnRow; ++i)
                    if (st.on[row][i].name) o.push_back(strikes(st, row, i));
            r.owes.push_back(o);
        }
    }
    r.dropped = s.dropped;
    return r;
}

struct Set {
    int at[kKnobs];
};
struct Knobs {
    uint8_t v[kKnobs];
};
Knobs knobsOf(const Set& s) {
    Knobs k;
    for (int i = 0; i < kKnobs; ++i) k.v[i] = (uint8_t)((s.at[i] * 256 + 128) / (2 * stopsOf(i)));
    return k;
}
constexpr int kNever = 4;   // TERM's stop
const Set kFullShop = {{3, 3, 2, 8}};

int changed(const Hits& a, const Hits& b) {   // percent: another moment or another sound
    std::set<std::pair<uint32_t, int>> A, B;
    for (const groove::Hit& h : a) A.insert({h.tick, h.channel << 8 | h.value});
    for (const groove::Hit& h : b) B.insert({h.tick, h.channel << 8 | h.value});
    int same = 0;
    for (const auto& x : A) same += (int)B.count(x);
    const int either = (int)(A.size() + B.size()) - same;
    return either ? 100 * (either - same) / either : 0;
}
std::string drawn(const Run& r, int bar, int ch) {
    std::string s((size_t)kSteps, '.');
    for (const groove::Hit& h : r.hits)
        if ((int)h.tick / kBar == bar && h.channel == ch) s[h.tick % (Tick)kBar / kStep] = 'x';
    return s;
}

// BUYS 1, three bars, no interest: each sound comes back once a bar, where it stood
void testWhatItBuys() {
    const Run r = run(knobsOf({{1, 0, kNever, 8}}).v, kTakes[0]);
    for (const groove::Hit& h : r.hits) {
        const auto& was = r.named.at(h.value);
        CHECK((int)(h.tick % (Tick)kBar) == was.second * kStep, "sound %d stood on step %d, comes back at tick %u",
              h.value, was.second, h.tick % (Tick)kBar);
        CHECK(h.channel == kAll || h.channel == was.first, "sound %d of shelf %d on channel %d", h.value, was.first,
              h.channel);
    }
    CHECK(r.perBar(0) == 0 && r.perBar(6) > 0, "nothing before it bought, %d hits in bar 7", r.perBar(6));
    const Run none = run(knobsOf({{0, 3, 2, 8}}).v, kTakes[0]);
    CHECK(none.hits.empty(), "BUYS NOTHING, and %zu hits", none.hits.size());
    // it learns a bar that repeats: a sound of each height a bar, each time from another place
    const Run three = run(knobsOf({{3, 0, kNever, 8}}).v, kTakes[0]);
    for (const auto& want : {std::make_pair((int)kLow, "x......x..x....."),
                             {(int)kMiddle, "....x.......x..."},
                             {(int)kHigh, "...x..x.......x."}})
        CHECK(drawn(three, 6, want.first) == want.second, "shelf %d plays %s", want.first,
              drawn(three, 6, want.first).c_str());
}

// A thing that owes n strikes n times, nearly even, itself first
void testSpread() {
    const char* const want[] = {"x...............", "x.......x.......", "x.....x.....x...",
                                "x...x...x...x...", "x..x..x...x.x...", "x..x..x.x..x..x."};
    for (int n = 1; n <= kSteps; ++n) {
        std::string s;
        int count = 0, last = 0, near = kSteps, far = 0;
        for (int q = 0; q < kSteps; ++q) {
            const bool on = falls(n, q);
            s += on ? 'x' : '.';
            if (on && q) near = std::min(near, q - last), far = std::max(far, q - last);
            if (on) last = q, ++count;
        }
        near = std::min(near, kSteps - last), far = std::max(far, kSteps - last);
        CHECK(count == n && s[0] == 'x' && far - near <= 2, "%d strikes: %s", n, s.c_str());
        if (n <= 6) CHECK(s == want[n - 1], "%d strikes: %s", n, s.c_str());
    }
}

void testInterest() {
    for (int p = 0; p < kPresets; ++p) {
        const uint8_t* const k = kPreset[p].knobs;
        const int term = termBars(stopAt(kTerm, k[kTerm])), rate = percent(stopAt(kRate, k[kRate]));
        const Take& t = kTakes[0];
        const Run r = run(k, t);
        printf("  %-13s", kPreset[p].name);
        for (int b = 0; b < bounds::kBars; ++b) printf(" %d", r.perBar(b));
        printf("\n");
        if (!rate || !term) continue;
        const int first = t.once, call = first + term;   // the bar in which all is called in
        if (call + 1 >= bounds::kBars) continue;
        int called = -1;
        for (int b = first; b < bounds::kBars && called < 0; ++b)
            if (r.perBar(b) == 1 && r.perBar(b, kLow) == 1 && r.perBar(b, kHigh) == 1) called = b;
        CHECK(abs(called - call) <= bounds::kTermOff, "%s: called in in bar %d, not %d", kPreset[p].name, called + 1,
              call + 1);
        for (int b = first + 1; b < call; ++b)
            CHECK(r.perBar(b) + bounds::kDip >= r.perBar(b - 1), "%s: bar %d has %d hits after %d", kPreset[p].name,
                  b + 1, r.perBar(b), r.perBar(b - 1));
        CHECK(100 * r.perBar(call - 1) >= bounds::kClimbMin * r.perBar(first), "%s climbs from %d to %d",
              kPreset[p].name, r.perBar(first), r.perBar(call - 1));
        for (int b = 0; b < bounds::kBars; ++b)
            CHECK(r.perBar(b) <= bounds::kFullMost || (b + 1 < bounds::kBars && r.perBar(b + 1) == 1),
                  "%s: bar %d is full, and nothing is called in after it", kPreset[p].name, b + 1);
        for (const groove::Hit& h : r.hits)
            if ((int)h.tick / kBar == call) CHECK(h.tick % (Tick)kBar == 0 && h.vel == 127, "a stroke, then silence");
        for (int n : r.owes[(size_t)call + 1]) CHECK(n == 1, "%s: still owes %d after", kPreset[p].name, n);
    }
}

// Every bar played halves the debts; it plays under you only on beats 1 and 3, and never while you play every step
void testYouPay() {
    const uint8_t* const k = kPreset[kShortNotice].knobs;
    const Run never = run(k, kTakes[3]), halves = run(k, kTakes[1]);
    for (const auto& bar : never.owes)
        for (int n : bar) CHECK(n == 1, "you never stop, and something owes %d", n);
    for (int b = 1; b < bounds::kBars; ++b)
        CHECK(never.perBar(b) <= bounds::kUnderYouMost, "%d hits under your bar %d", never.perBar(b), b + 1);
    int most = 0, called = 0;
    for (size_t b = 0; b < halves.owes.size(); ++b)
        for (int n : halves.owes[b]) most = std::max(most, n);
    for (int b = 4; b < bounds::kBars; ++b) called += halves.perBar(b) == 0;
    CHECK(most >= 2 && !called, "two on, two off: owes %d at most, %d silent bars", most, called);
    for (const Take& t : kTakes)
        for (const groove::Hit& h : run(k, t).hits) {
            const int bar = (int)h.tick / kBar, step = (int)(h.tick % (Tick)kBar) / kStep;
            if (!playsIn(t, bar)) continue;
            bool you = false;   // in the 16th before
            for (const Sound& x : *t.bars[bar & 1]) you = you || x.step == step - 1;
            CHECK(!you || step % 8 == 0, "%s: over you in bar %d, step %d", t.name, bar + 1, step + 1);
        }
}

// Lanes that name nothing: steps, a Phrase, keys, another World's. {step, height, vel}
using Tune = std::vector<Sound>;
struct Lane {
    const char* name;
    Tune bar[2];
    int plays, of;   // bars
};
const Lane kLanes[] = {
    {"kick on every beat",
     {{{0, 64, 120}, {4, 64, 110}, {8, 64, 120}, {12, 64, 110}},
      {{0, 64, 120}, {4, 64, 110}, {8, 64, 120}, {12, 64, 110}}},
     1,
     1},
    {"snare, 2 and 4", {{{4, 64, 110}, {12, 64, 120}}, {{4, 64, 110}, {12, 64, 120}, {15, 64, 40}}}, 1, 1},
    {"one hit a bar", {{{0, 64, 100}}, {{0, 64, 100}}}, 1, 1},
    {"bass, two notes",
     {{{0, 4, 110}, {6, 4, 90}, {8, 124, 100}, {14, 4, 80}}, {{0, 4, 110}, {3, 124, 90}, {10, 4, 100}}},
     1,
     1},
    {"bass, octaves",
     {{{0, 4, 110}, {4, 64, 90}, {8, 4, 100}, {12, 64, 80}}, {{0, 4, 110}, {4, 64, 90}, {8, 4, 100}, {12, 64, 80}}},
     1,
     1},
    {"melody, two bars of four",
     {{{0, 64, 100}, {3, 81, 90}, {6, 98, 100}, {10, 72, 80}, {14, 47, 90}}, {{0, 98, 100}, {4, 81, 90}, {8, 55, 100}}},
     2,
     4},
    {"all sixteenths", {{}, {}}, 1, 1},
};
Run lane(const uint8_t* knobs, const Lane& l, int bars) {
    Run r;
    Slot s;
    start(s, &pawnshop::kDesc, 1, knobs);
    TimedHit h[64];
    for (Tick t = 0; t < (Tick)(bars * kBar); ++t) {
        const int bar = (int)(t / kTicksPerBar), step = (int)(t % kTicksPerBar) / kStep;
        WorldHit heard[4];
        int n = 0;
        if (t % kStep == 0 && bar % l.of < l.plays) {
            for (const Sound& x : l.bar[bar & 1])
                if (x.step == step) heard[n++] = WorldHit{0, (uint8_t)x.vel, (uint8_t)x.row, 0};
            if (l.bar[0].empty()) heard[n++] = WorldHit{0, (uint8_t)(60 + 13 * step % 60), 64, 0};
        }
        const int out = worlds::tick(s, t, h, 64, n ? heard : nullptr, (uint8_t)n);
        for (int i = 0; i < out; ++i) r.hits.push_back({h[i].tick, h[i].channel, h[i].vel, h[i].value, h[i].rank});
    }
    return r;
}
// The shop trades with every lane: each preset is heard within two bars, climbs, is called in and starts again, and
// says only heights it heard.
void testAnyLane() {
    for (int p = 0; p < kPresets; ++p) {
        int first = 0, last = 0;
        for (const Lane& l : kLanes) {
            const Run r = lane(kPreset[p].knobs, l, bounds::kBars);
            printf("  %-13s %-25s", kPreset[p].name, l.name);
            for (int b = 0; b < bounds::kBars; ++b) printf(" %d", r.perBar(b));
            printf(" |");
            for (int ch = 0; ch < kAll; ++ch) {
                int n = 0;
                for (int b = 0; b < bounds::kBars; ++b) n += r.perBar(b, ch);
                printf(" %d", n);
                CHECK(n || room(stopAt(kShelves, kPreset[p].knobs[kShelves]) + 1, ch) == 0,
                      "%s, %s: shelf %d stays empty", kPreset[p].name, l.name, ch);
            }
            printf("\n");
            CHECK(r.perBar(0) + r.perBar(1) > 0, "%s, %s: silent for two bars", kPreset[p].name, l.name);
            for (const groove::Hit& h : r.hits) CHECK(h.value >= 4 && h.value <= 124, "a height it never heard");
            const int term = termBars(stopAt(kTerm, kPreset[p].knobs[kTerm]));
            if (!term || !percent(stopAt(kRate, kPreset[p].knobs[kRate]))) continue;
            for (int call = 2 * term - 1; call < bounds::kBars; call += term)   // a phrase's last bar, every time
            {
                first += r.perBar(call - term + 1), last += r.perBar(call - 1);
                CHECK(r.perBar(call) == 1 && r.perBar(call - 1) >= r.perBar(call - term + 1),
                      "%s, %s: from %d hits to %d, then %d where all is called in", kPreset[p].name, l.name,
                      r.perBar(call - term + 1), r.perBar(call - 1), r.perBar(call));
            }
        }
        CHECK(100 * last >= bounds::kPlainClimb * first, "%s climbs from %d to %d", kPreset[p].name, first, last);
    }
}

// HEARS turned from a melody to a kick: within two terms the kick is on every shelf that has room
void testAnotherLane() {
    for (int p = 0; p < kPresets; ++p) {
        const int term = termBars(stopAt(kTerm, kPreset[p].knobs[kTerm])), turns = term ? 2 * term : 16;
        Slot s;
        start(s, &pawnshop::kDesc, 1, kPreset[p].knobs);
        TimedHit h[64];
        for (Tick t = 0; t < (Tick)(turns + 32) * kBar; ++t) {
            const int bar = (int)(t / kTicksPerBar), step = (int)(t % kTicksPerBar) / kStep;
            const bool on = !(t % kStep) && !(step % 4);
            const WorldHit hit{0, 100, bar < turns ? heightOf(step / 2 - 2) : heightOf(0), 0};
            worlds::tick(s, t, h, 64, on ? &hit : nullptr, on);
        }
        const State& now = *reinterpret_cast<const State*>(s.state);
        CHECK(now.low == now.high, "%s: it still counts from %d to %d", kPreset[p].name, now.low, now.high);
        for (int r = 0; r < kRows; ++r) {
            bool kick = false;
            for (const Thing& x : now.on[r]) kick |= x.name == heightOf(0);
            CHECK(kick || !room(stopAt(kShelves, kPreset[p].knobs[kShelves]) + 1, r), "%s: no kick on shelf %d",
                  kPreset[p].name, r);
        }
    }
}

// The strip keeps the last few sounds only: what is gone is never played
void testNamesEnd() {
    for (int kept : {3, 8, 20}) {
        How h;
        h.kept = kept;
        h.bars = 96;
        CHECK(run(kPreset[kShortNotice].knobs, kTakes[1], h).dead == 0, "%d kept: a sound that is gone was played",
              kept);
    }
    Slot s;
    start(s, &pawnshop::kDesc, 1, kPreset[kShortNotice].knobs);
    TimedHit h[64];
    s.oldest = kNoneLeft;
    const WorldHit nameless{0, 100, 0, 0};
    int n = 0;
    for (Tick t = 0; t < 8 * kTicksPerBar; ++t)
        n += worlds::tick(s, t, h, 64, t % 96 ? nullptr : &nameless, t % 96 == 0);
    CHECK(!n, "a sound with no name is not bought, and %d hits", n);
}

void testEveryStopIsHeard() {
    How how;
    how.bars = 32;
    for (int k = 0; k < kKnobs; ++k) {
        int least = 100;
        for (int stop = 0; stop + 1 < stopsOf(k); ++stop) {
            Set a = kFullShop, b = a;
            a.at[k] = stop;
            b.at[k] = stop + 1;
            const int c = changed(run(knobsOf(a).v, kTakes[4], how).hits, run(knobsOf(b).v, kTakes[4], how).hits);
            printf(" %d", c);
            CHECK(c >= bounds::kHeard[k], "%s, stop %d to %d: %d%% of the hits change, not %d",
                  pawnshop::kDesc.knob[k].name, stop + 1, stop + 2, c, bounds::kHeard[k]);
            least = std::min(least, c);
        }
        printf("  %-8s least change of a stop: %d%% of the hits\n", pawnshop::kDesc.knob[k].name, least);
    }
}

void testMischief() {
    How some, full;
    some.mischief = 64;
    full.mischief = 127;
    const Run none = run(kPreset[kShortNotice].knobs, kTakes[0]), a = run(kPreset[kShortNotice].knobs, kTakes[0], some),
              b = run(kPreset[kShortNotice].knobs, kTakes[0], full);
    CHECK(!none.mischief && a.mischief > 0 && b.mischief > a.mischief, "MISCHIEF acts %d, %d times", a.mischief,
          b.mischief);
    CHECK(changed(none.hits, b.hits) >= 5, "MISCHIEF changes %d%%", changed(none.hits, b.hits));
}

void testPresets() {
    for (int p = 0; p < kPresets; ++p)
        for (const Take& t : kTakes)
            for (const uint8_t m : {(uint8_t)0, (uint8_t)127}) {
                How how;
                how.mischief = m;
                how.seed = kSeed[1];
                const Run r = run(kPreset[p].knobs, t, how);
                CHECK(!r.dropped, "%s, %s: the host dropped %u", kPreset[p].name, t.name, r.dropped);
                for (int ch = 0; ch < kChannels; ++ch)
                    CHECK(groove::minSameChannelGap(r.hits, ch) >= bounds::kMinSameChannelGap, "%s, %s, channel %d",
                          kPreset[p].name, t.name, ch);
                CHECK(!r.hits.empty(), "%s, %s: silent", kPreset[p].name, t.name);
            }
}

void testReadings() {
    const Run r = run(kPreset[kShortNotice].knobs, kTakes[0]);
    for (int i = 0; i < 3; ++i) {
        const auto e = std::minmax_element(r.reading[i].begin(), r.reading[i].end());
        CHECK(*e.second - *e.first > 65535 * 15 / 100, "reading %s moves only %d", pawnshop::kDesc.readingName[i],
              *e.second - *e.first);
    }
}

void testRanks() {
    int ranks[cap::kRanks] = {};
    const Run r = run(kPreset[kShortNotice].knobs, kTakes[0]);
    for (const groove::Hit& h : r.hits) ++ranks[h.rank];
    for (int k = 0; k < cap::kRanks; ++k) CHECK(ranks[k] > 0, "no hits of rank %d", k);
}

// What it keeps is wiped by nothing but PLAY, so an hour's silence and wild knobs must leave it whole.
void testLongAndRestless() {
    Slot s;
    start(s, &pawnshop::kDesc, 1, kPreset[kShortNotice].knobs);
    TimedHit h[64];
    const WorldHit one{1, 100, 1, 0};
    s.oldest = 1;
    int n = 0;
    constexpr Tick kLong = 400 * kTicksPerBar;
    for (Tick t = 0; t < kLong; ++t) n += worlds::tick(s, t, h, 64, t ? nullptr : &one, t == 0);
    CHECK(n > 800, "a sound left for 400 bars: %d hits", n);
    for (Tick t = 0; t < 64 * kTicksPerBar; ++t) {
        for (int k = 0; k < kKnobs; ++k) s.knobs[k] = (uint8_t)((t * (Tick)(7 + 6 * k)) >> 3 & 127);
        const int m = worlds::tick(s, kLong + t, h, 64, t % 24 == 0 ? &one : nullptr, t % 24 == 0);
        for (int i = 0; i < m; ++i)
            CHECK(h[i].channel < kChannels && h[i].vel >= 1 && h[i].vel <= 127 && h[i].value == 1,
                  "a hit out of range");
    }
    CHECK(!s.dropped, "dropped %u", s.dropped);
}

void testWhySilent() {
    for (int on = 0; on < stopsOf(kShelves); ++on)
        for (int buys = 0; buys < stopsOf(kBuys); ++buys) {
            const Knobs k = knobsOf({{buys, 3, 2, on}});
            int rang[kChannels] = {};
            for (const Take& t : kTakes)
                for (const groove::Hit& h : run(k.v, t).hits) ++rang[h.channel];
            for (uint8_t ch = 0; ch < kChannels; ++ch) {
                const char* const w = pawnshop::kDesc.why(k.v, ch, 0);
                CHECK(!rang[ch] == (w != nullptr),
                      "BUYS %d, SHELVES %d: channel %d rang %d times, the title says \"%s\"", buys, on + 1, ch,
                      rang[ch], w ? w : "");
            }
        }
}

// The page: what it costs, what moves, and that every stop of every knob is seen
struct Page {
    static constexpr int kTilesX = 30, kTilesY = 27, kPx = gfx::kWidth * gfx::kHeight;
    std::string still_, cast_;
    gfx::Backdrop still, cast;
    std::vector<uint8_t> arena = std::vector<uint8_t>(gfx::kFrameArenaBytes);
    std::vector<uint16_t> px = std::vector<uint16_t>(kPx), was = px;
    size_t most = 0;
    explicit Page(const std::string& art) {
        const auto load = [&](const char* name, std::string& bytes, gfx::Backdrop& b) {
            std::ifstream f(art + name, std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(f), {});
            CHECK(gfx::Backdrop::parse(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), b), "%s", name);
        };
        load("pawnshop.nbd", still_, still);
        load("pawnshop_cast.nbd", cast_, cast);
    }
    void draw(const State& s, const uint8_t* knobs, bool plays, Tick now, int rest = 0) {
        FaceIn in{};
        in.st = &s;
        in.knobs = knobs;
        in.channel = kNoChannel;
        in.cast = &cast;
        in.still = &still;
        in.plays = plays;
        in.now = now;
        in.rest = (uint16_t)rest;
        in.lane[kLow] = 0xe06040, in.lane[kMiddle] = 0x5a8ae8, in.lane[kHigh] = 0x58d0a8;
        in.hears = 0xc8a040;
        gfx::Canvas c(arena.data(), arena.size());
        c.begin(still);
        kDesc.face(in, c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
        CHECK(!c.overflowed(), "the page fits its list");
        most = c.used() > most ? c.used() : most;
        was.swap(px);
        for (int y = 0; y < gfx::kHeight; y += 20) c.raster(&px[(size_t)y * gfx::kWidth], y, 20);
    }
    int tiles() const {   // that the last picture changed
        bool changed[kTilesX * kTilesY] = {};
        for (int i = 0; i < kPx; ++i)
            if (px[i] != was[i]) changed[i / gfx::kWidth / 20 * kTilesX + i % gfx::kWidth / 32] = true;
        return (int)std::count(std::begin(changed), std::end(changed), true);
    }
    int brighter() const {   // of a thousand pixels, how many swung by more than a tenth
        const auto grey = [](uint16_t v) { return (v >> 11) * 2 * 3 + (v >> 5 & 63) * 6 + (v & 31) * 2; };
        int n = 0;
        for (int i = 0; i < kPx; ++i) n += abs(grey(px[i]) - grey(was[i])) > 63;
        return (int)(n * 1000LL / kPx);
    }
};

void testPage(const std::string& art) {
    Page page(art);
    const uint8_t knobs[kKnobs] = {127, 100, 40, 127};   // four bars' term
    Slot s;
    start(s, &pawnshop::kDesc, kSeed[0], knobs);
    s.oldest = 1;
    TimedHit h[64];
    constexpr int kPicture = 5;   // ticks, at 30 a second and 92 BPM
    int most = 0, sum = 0, n = 0, swing = 0, bought = 0, shut = 0;
    State filled{};
    for (Tick t = 0; t < 14 * kTicksPerBar; ++t) {
        WorldHit heard[1];
        const int step = (int)(t / kStep % kSteps), bar = (int)(t / kTicksPerBar);
        int k = 0;
        if (bar < 4 && t % kStep == 0)
            for (const Sound& q : bar & 1 ? kChops : kBeat)
                if (q.step == step)
                    heard[k++ & 0] = WorldHit{(uint8_t)q.row, (uint8_t)q.vel, (uint8_t)(1 + t / kStep), 0};
        worlds::tick(s, t, h, 64, k ? heard : nullptr, k ? 1 : 0);
        if (t % kPicture) continue;
        const State& now = *reinterpret_cast<const State*>(s.state);
        page.draw(now, knobs, true, t);
        if (!t) continue;
        const int tiles = page.tiles();
        most = tiles > most ? tiles : most;
        sum += tiles, ++n;
        swing = std::max(swing, page.brighter());
        for (const Thing& b : now.bought) bought += b.name != 0;
        shut += now.called;
        if (bar == 7) filled = now;
    }
    CHECK(bought && shut, "the run buys and calls in");
    CHECK(sum / n <= 30 && most <= 260, "a picture changes %d tiles, %d at most", sum / n, most);
    CHECK(swing < 100, "from one picture to the next %d of 1000 pixels swing", swing);

    for (int knob = 0; knob < kKnobs; ++knob)
        for (int at = 0; at < stopsOf(knob); ++at) {
            uint8_t k[kKnobs] = {127, 100, 64, 127};
            k[knob] = (uint8_t)((at * 128 + 64) / stopsOf(knob));
            page.draw(filled, k, false, 0, kRestTicks);
            CHECK(!at || page.tiles(), "stopped, knob %d's stop %d is seen", knob, at);
        }
    page.draw(filled, knobs, false, 0, kRestTicks);
    page.draw(filled, knobs, false, 0, 2 * kRestTicks);
    CHECK(!page.tiles(), "it has come to rest");

    for (int fill = 0; fill <= UINT8_MAX; fill += 15) {   // a garbled copy
        State g;
        memset(&g, fill, sizeof g);
        const uint8_t far[kKnobs] = {(uint8_t)fill, (uint8_t)fill, (uint8_t)fill, (uint8_t)fill};
        for (const bool plays : {false, true}) page.draw(g, far, plays, (Tick)fill * 1021);
    }
    printf("page: %d tiles a picture, %d at most; %d bytes of display list\n", sum / n, most, (int)page.most);
}

}   // namespace

int main() {
    testWhatItBuys();
    testSpread();
    testInterest();
    testYouPay();
    testAnyLane();
    testAnotherLane();
    testNamesEnd();
    testEveryStopIsHeard();
    testMischief();
    testPresets();
    testReadings();
    testRanks();
    testLongAndRestless();
    testWhySilent();
    const std::string here = __FILE__;
    testPage(here.substr(0, here.find_last_of('/') + 1) + "../board/backdrops/");
    groove::testGolden(pawnshop::kDesc, kSeed, [](int p, uint32_t seed, uint8_t mischief) {
        How how;
        how.seed = seed;
        how.mischief = mischief;
        return run(kPreset[p].knobs, kTakes[1], how).hits;
    });
    return done();
}
