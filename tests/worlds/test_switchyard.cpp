// SWITCHYARD (#1612): the promises of the trial Jordan picked, on the kernel. What the page shows is what is heard; beat 1 stays and like swaps with
// like; no order comes twice in a row; home is home; a turned knob answers at once; what a step plays is settled before the sequencer asks. Then
// what every World holds: exact CYCLE loops, MISCHIEF as the only noise, a garbled copy, and goldens per preset x 3 seeds x 16 bars.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fstream>
#include <initializer_list>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "SwitchyardBounds.h"
#include "core/Random.h"
#include "gfx/Backdrop.h"
#include "gfx/Canvas.h"
#include "worlds/Registry.h"
#include "worlds/Switchyard.h"
#include "worlds/WorldHost.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace worlds;
using namespace worlds::switchyard;

namespace {
constexpr uint32_t kSeed[bounds::kSeeds] = {1, 0xC0FFEE, 20261224};
constexpr int kStep = cap::kTicksPerStep, kBeatSteps = cap::kStepsPerBeat, kBeat = (int)kTicksPerBeat, kRound = 2 * (int)kTicksPerBar;
constexpr uint8_t kAll = 127, kOff = 0;
constexpr uint8_t kHomeAt[] = {0, 38, 64, 90, 115};   // HOME: ALWAYS, 4, 8, 16 BARS, NEVER
constexpr uint8_t kNever = kHomeAt[4];

const State& stateOf(const Slot& s) { return *reinterpret_cast<const State*>(s.state); }

// The host's part: every line asks for its own step and the next, then the ticks of the step run
struct Yard {
    Slot slot;
    Tick t;
    uint8_t knob[kKnobs];
    uint8_t ahead = 0;       // what the line before was told about this step
    int fired = 0;
    Yard(const uint8_t* k, uint32_t seed = kSeed[0], Tick from = 0, uint8_t mischief = 0, uint8_t cycle = 0) : t(from) {
        memcpy(knob, k, sizeof knob);
        start(slot, &kDesc, seed, knob);
        slot.mischief = mischief;
        setCycle(slot, cycle);
    }
    const State& st() const { return stateOf(slot); }
    int step() const { return (int)(t / kStep); }
    void ticks(int n) {
        TimedHit h[8];
        for (; n-- > 0; ++t) {
            if (t % kStep == 0) memcpy(slot.knobs, knob, sizeof knob);
            const int hits = tick(slot, t, h, 8);
            CHECK(!hits, "it proposes no hits");
            fired += slot.mischiefFired;
        }
    }
    // The line of the next step, and the step: what it answers
    uint8_t line() {
        const uint8_t now = (uint8_t)ride(slot, t);
        ahead = (uint8_t)ride(slot, t + kStep);
        ticks(kStep);
        return now;
    }
};

// What a step reads: the tram and the place in its beat
struct Read { int tram, at; bool back, twice; };
Read readOf(int step, uint8_t answer) {
    const int named = (step + (answer & kRideStep)) & (kRideSteps - 1);
    return {named / kBeatSteps, named % kBeatSteps, (answer & kRideBack) != 0, (answer & kRideTwice) != 0};
}
int doorOf(int step) { return step % kRideSteps / kBeatSteps; }
int likeOf(int door) { return !door ? 0 : door & 1 ? 1 : 2; }

// The trams as they are heard, a letter a beat: small when it runs backwards, a dot behind one that comes in pieces
struct Round { std::string text; int order[kDoors]; };
std::vector<Round> rounds(Yard& y, int n) {
    std::vector<Round> all;
    for (int r = 0; r < n; ++r) {
        Round h;
        for (int d = 0; d < kDoors; ++d) {
            const int at = y.step();
            Read first{}, last{};
            for (int i = 0; i < kBeatSteps; ++i) { last = readOf(at + i, y.line()); if (!i) first = last; }
            h.order[d] = first.tram;
            h.text += (char)((first.back ? 'a' : 'A') + first.tram);
            if (last.twice || last.at != (first.back ? 0 : kBeatSteps - 1)) h.text += '.';
        }
        all.push_back(h);
    }
    return all;
}
bool isHome(const Round& h) { for (int d = 0; d < kDoors; ++d) if (h.order[d] != d) return false; return true; }

void testHome() {   // nobody out of place: every step is the lane's own, on any bar it starts on
    for (Tick from : {(Tick)0, (Tick)kTicksPerBar, (Tick)(3 * kTicksPerBar)})
        for (const auto& k : {std::vector<uint8_t>{kAll, kOff, kAll, kHomeAt[0]}, {kOff, kOff, kAll, kNever}}) {
            Yard y(k.data(), 1, from);
            for (int i = 0; i < 8 * kRideSteps; ++i) { const int a = y.line(); CHECK(a == 0, "all home, step %d answers %d", i, a); }
        }
}

void testShownIsHeard() {   // knobs turned at any moment: the tram the page shows in the door is the tram that plays, for its whole beat
    uint32_t r = 7;
    const auto roll = [&](uint32_t n) { r = core::mix32(r + 0x9e3779b9u); return core::below(r, n); };
    int steps = 0;
    for (int run = 0; run < 40; ++run) {
        uint8_t k[kKnobs] = {80, 48, 80, 38};
        Yard y(k, roll(1u << 30), (Tick)(roll(4) * kTicksPerBar), run & 1 ? kAll : kOff);
        int tram = 0;
        bool back = false;
        for (int i = 0; i < 2000; ++i, ++steps) {
            const int at = y.step(), door = doorAt(y.st(), y.t);
            if (y.st().from != kNone && at % kBeatSteps == 0) { tram = tramAt(y.st().order, door); back = y.st().tails >> door & 1; }
            const uint8_t a = (uint8_t)ride(y.slot, y.t);
            const Read got = readOf(at, a);
            if (y.st().from != kNone) {
                const int want = (tram - door + doorOf(at)) & (kDoors - 1);
                CHECK(got.tram == want && got.back == back, "run %d step %d: door %d shows %c, hears %c", run, i, door + 1, 'A' + want, 'A' + got.tram);
                CHECK(tramAt(y.st().order, door) == tram, "the tram that is out stays the one that came out");
            }
            y.line();
            uint32_t seen = 0;
            for (int d = 0; d < kDoors; ++d) seen |= 1u << tramAt(y.st().order, d);
            CHECK(seen == 0xff, "eight trams, each once");
            if (roll(9) == 0) y.knob[roll(kKnobs)] = (uint8_t)roll(128);
        }
    }
    CHECK(steps == 80000, "ran");
}

void testByItself() {   // beat 1 stays, like swaps with like, a swap is heard, and no order comes again soon
    int out = 0, heard = 0;
    for (uint32_t seed : kSeed) {
        const uint8_t k[kKnobs] = {kAll, kOff, 48, kNever};
        Yard y(k, seed);
        std::vector<std::string> past;
        for (const Round& h : rounds(y, 64)) {
            CHECK(h.order[0] == 0, "the first beat stays: %s", h.text.c_str());
            for (int d = 0; d < kDoors; ++d) {
                CHECK(likeOf(h.order[d]) == likeOf(d), "like with like: %s", h.text.c_str());
                if (h.order[d] == d) continue;
                ++out;
                heard += h.order[d] % 4 != d % 4;
            }
            if (!isHome(h)) for (size_t i = past.size(); i-- > 0 && past.size() - i <= bounds::kNoRepeat;) CHECK(past[i] != h.text, "%s comes again after %d rounds", h.text.c_str(), (int)(past.size() - i));
            past.push_back(h.text);
        }
    }
    CHECK(out > 200 && heard * 100 >= bounds::kHeardPct * out, "a tram out of its door is on another beat of the bar: %d of %d", heard, out);
}

void testHomeRounds() {   // HOME turned at any moment: a round that is due home plays as written, from its third beat at the latest
    uint32_t r = 3;
    const auto roll = [&](uint32_t n) { r = core::mix32(r + 0x9e3779b9u); return core::below(r, n); };
    int due = 0;
    for (int run = 0; run < 30; ++run) {
        const uint8_t k[kKnobs] = {kAll, kOff, kOff, kHomeAt[1]};
        Yard y(k, roll(1u << 30));
        int next = 5 + (int)roll(12);
        for (int beat = 0; beat < 200; ++beat) {
            const int door = beat % kDoors, at = y.step();
            const Read got = readOf(at, y.line());
            if (homeRound(y.st(), y.st().round) && door > 1 && beat != next + 1) { ++due; CHECK(got.tram == door, "run %d beat %d: due home, door %d plays %c", run, beat, door + 1, 'A' + got.tram); }
            y.line();
            if (beat == next) { y.knob[kHome] = kHomeAt[1 + roll(3)]; next += 2 + (int)roll(17); }
            y.line();
            y.line();
        }
    }
    CHECK(due > 500, "rounds were due home: %d", due);
    for (int h = 1; h <= 3; ++h) {   // ... and as often as its name says: 4, 8, 16 bars
        const uint8_t k[kKnobs] = {kAll, kOff, kOff, kHomeAt[h]};
        Yard y(k);
        const std::vector<Round> all = rounds(y, 33);
        for (int i = 0; i < 33; ++i) CHECK(isHome(all[(size_t)i]) == ((i & ((1 << h) - 1)) == (1 << h) - 1), "HOME stop %d: round %d plays %s", h, i, all[(size_t)i].text.c_str());
    }
}

void testAnswers() {   // a turned knob is seen at once and heard soon, whatever beat it is turned on
    for (int at = kRideSteps; at < 3 * kRideSteps; ++at) {
        const auto ready = [&](const std::vector<uint8_t>& k) { Yard y(k.data()); while (y.step() < at) y.line(); return y; };
        for (int v = 1; v <= kPairs; ++v) {   // SHUNT up a pair: a swap now
            Yard y = ready({(uint8_t)(v * 32 - 16), kOff, 48, kNever});
            const uint32_t was = y.st().order;
            y.knob[kShunt] = (uint8_t)(v * 32 + 16);
            y.ticks(kStep);
            CHECK(y.st().order != was, "SHUNT %d to %d on step %d moves nobody", v - 1, v, at);
        }
        for (int v = 1; v < 4; ++v) {   // TURNED: a tram turns now, and the next of the three it may be is at most half a round away
            Yard y = ready({kOff, (uint8_t)(v * 32 - 16), 48, kNever});
            const uint8_t was = y.st().turned;
            y.knob[kTurned] = (uint8_t)(v * 32 + 16);
            y.ticks(kStep);
            CHECK(y.st().turned != was && __builtin_popcount(y.st().turned) == v, "TURNED %d on step %d", v, at);
        }
        for (int v = 1; v < 4; ++v) {   // CUT: a beat in pieces within two beats
            Yard y = ready({kOff, kOff, kOff, kNever});
            y.knob[kCut] = (uint8_t)(v * 32 + 16);
            int heard = -1;
            for (int i = 0; i < 2 * bounds::kAnswerBeats * kBeatSteps && heard < 0; ++i) if (y.line()) heard = i;
            CHECK(heard >= 0 && heard <= bounds::kAnswerBeats * kBeatSteps + kBeatSteps / 2, "CUT %d turned on step %d is heard after %d steps", v, at, heard);
        }
        Yard y = ready({kAll, kOff, 48, kNever});   // HOME at ALWAYS: all home within a round and a beat
        y.knob[kHome] = kHomeAt[0];
        int beats = 0;
        while (y.st().order != kHomeOrder && beats < 4 * kDoors) { for (int i = 0; i < kBeatSteps; ++i) y.line(); ++beats; }
        CHECK(beats <= bounds::kHomeBeats, "ALWAYS turned on step %d: home after %d beats", at, beats);
    }
}

void testSettled() {   // World.h, RIDE b: the sequencer reads a step ahead, and the answer on the line is the same one
    for (const WorldPreset& p : kPreset)
        for (uint32_t seed : kSeed)
            for (Tick from : {(Tick)0, (Tick)kTicksPerBar}) {
                Yard y(p.knobs, seed, from, kAll);
                for (int i = 0; i < 64 * kRideSteps; ++i) {
                    const uint8_t told = y.ahead, now = (uint8_t)ride(y.slot, y.t);
                    if (i) CHECK(told == now, "%s: step %d was told %02x, plays %02x", p.name, i, told, now);
                    y.line();
                }
            }
}

void testCycle() {   // at MISCHIEF 0 a loop is the same every time; so is every PLAY
    for (const WorldPreset& p : kPreset)
        for (int bars : {2, 4, 8, 16}) {
            Yard y(p.knobs, kSeed[1], 0, 0, (uint8_t)bars), again(p.knobs, kSeed[1], 0, 0, (uint8_t)bars);
            const std::vector<Round> all = rounds(y, 2 * bars), twin = rounds(again, 2 * bars);
            std::set<std::string> kinds;
            for (int i = 0; i < 2 * bars; ++i) {
                CHECK(all[(size_t)i].text == all[(size_t)(i % (bars / 2))].text, "%s, CYCLE %d bars: round %d plays %s", p.name, bars, i, all[(size_t)i].text.c_str());
                CHECK(all[(size_t)i].text == twin[(size_t)i].text, "two PLAYs, one order");
                kinds.insert(all[(size_t)i].text);
            }
            CHECK((int)kinds.size() >= bars / 4 + 1 || bars == 2, "%s, CYCLE %d bars: something happens", p.name, bars);
            CHECK(kinds.size() > 1 || !isHome(all[0]), "%s, CYCLE %d bars: ... in the first two bars too", p.name, bars);
        }
}

void testMischief() {   // MISCHIEF swaps across the backbeat now and then, says so, and leaves the first beat alone
    for (uint32_t seed : kSeed) {
        const uint8_t k[kKnobs] = {80, kOff, 48, kNever};
        Yard plain(k, seed), y(k, seed, 0, 64);
        CHECK((rounds(plain, 64), plain.fired == 0), "MISCHIEF 0 never fires");
        int across = 0, shuffled = 0;
        for (const Round& h : rounds(y, 128)) {
            CHECK(h.order[0] == 0, "the first beat stays: %s", h.text.c_str());
            int n = 0;
            for (int d = 0; d < kDoors; ++d) n += likeOf(h.order[d]) != likeOf(d);
            shuffled += !isHome(h);
            across += n > 0;
        }
        CHECK(y.fired && across * 100 >= bounds::kMischiefPct * shuffled, "half way up: %d of %d rounds cross the backbeat", across, shuffled);
    }
}

void testStart() {   // PLAY, or a Ground that comes in on any bar: the first beat as written, the first swaps heard in the first two bars
    for (Tick from : {(Tick)0, (Tick)kTicksPerBar, (Tick)(2 * kTicksPerBar), (Tick)(7 * kTicksPerBar)})
        for (uint32_t seed : kSeed) {
            const uint8_t k[kKnobs] = {48, kOff, 48, kNever};
            Yard y(k, seed, from);
            int moved = 0;
            for (int i = 0; i < kRideSteps; ++i) { const int a = y.line(); if (i < kBeatSteps) CHECK(!a, "its first beat is as written"); moved += a != 0; }
            CHECK(moved == 2 * kBeatSteps, "one pair swapped in its first two bars: %d steps moved", moved);
        }
}

void testGarbled() {   // the page draws from a copy: whatever is in it, the answers stay in range
    uint32_t r = 11;
    for (int i = 0; i < 20000; ++i) {
        State s;
        uint8_t* b = reinterpret_cast<uint8_t*>(&s);
        for (size_t k = 0; k < sizeof s; ++k) b[k] = (uint8_t)(r = core::mix32(r + 0x9e3779b9u));
        const uint8_t k[kKnobs] = {b[0], b[1], b[2], b[3]};
        const WorldIn in{(Tick)r, k, 0, 1, nullptr, 0};
        kDesc.ride(&s, in);
        Hand h{(uint32_t)(r % 8 + 1), (Tick)(r >> 3), (Tick)(r >> 5)};
        WorldIn held = in;
        held.hand = &h;
        kDesc.ride(&s, held);
        kDesc.lights(&s, held);
        const int d = doorAt(s, in.tick);
        CHECK(d >= 0 && d < kDoors && awayFrom(s.order) <= kDoors, "in range");
    }
}

void testGroove() {
    int away = 0;
    for (int p = 0; p < kPresets; ++p) {
        const bounds::Groove& g = bounds::kGroove[p];
        for (uint32_t seed : kSeed) {
            Yard y(kPreset[p].knobs, seed);
            int moved = 0, low = UINT16_MAX, high = 0;
            std::set<std::string> kinds;
            for (int r = 0; r < bounds::kRounds; ++r) {
                const Round h = rounds(y, 1)[0];
                for (int d = 0; d < kDoors; ++d) moved += h.order[d] != d;
                kinds.insert(h.text);
                const int now = y.slot.readings[0];
                if (r < bounds::kRounds / 2) { low = now < low ? now : low; high = now > high ? now : high; }
            }
            const int pct = moved * 100 / (bounds::kRounds * kDoors);
            printf("%-14s seed %8u: %2d%% of its beats moved, %d orders\n", kPreset[p].name, seed, pct, (int)kinds.size());
            CHECK(pct >= g.movedMin && pct <= g.movedMax, "%s moves %d%% of its beats", kPreset[p].name, pct);
            CHECK((int)kinds.size() >= g.ordersMin, "%s plays %d orders", kPreset[p].name, (int)kinds.size());
            if (high - low > away) away = high - low;
        }
    }
    CHECK(away * 100 >= bounds::kAwayPct * UINT16_MAX, "AWAY moves");
}

void testGoldens(const std::string& path) {
    std::string now;
    for (const WorldPreset& p : kPreset)
        for (uint32_t seed : kSeed) {
            Yard y(p.knobs, seed);
            now += std::string(p.name) + " " + std::to_string(seed) + ":";
            for (const Round& h : rounds(y, bounds::kRounds)) now += " " + h.text;
            now += "\n";
        }
    if (getenv("DBOY_UPDATE_GOLDEN")) { std::ofstream(path) << now; return; }
    std::ifstream f(path);
    const std::string want((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    CHECK(now == want, "orders differ from %s; got:\n%s", path.c_str(), now.c_str());
}

// ---- HANDS (World.h): the doors held, SWAP and HOME
struct Hands : Yard {
    using Yard::Yard;
    void hold(std::initializer_list<int> doors) {   // from the next line on, the newest last
        Hand h;
        for (int d : doors) h.keys = h.keys << 4 | (uint32_t)(d + 1);
        h.from = t;
        slot.hand = h;
    }
    void letGo(int ticksIn = 0) { slot.hand.let = t + (Tick)ticksIn; }
    void press(int key) { slot.pressed |= (uint8_t)(1u << (key - kSwapKey)); }
    Read read() { const int at = step(); return readOf(at, line()); }
};
uint8_t cutAt(int stop) { return (uint8_t)(stop * 32 + 16); }
constexpr int kPieceSteps[] = {4, 2, 1, 1};

void testHeld() {   // a held door keeps its tram coming in pieces of CUT, two take turns, the newest first; let go, the piece ends and the clock's door is where it would be
    for (int cut = 0; cut < 4; ++cut)
        for (int at = kRideSteps; at < 2 * kRideSteps; ++at)
            for (int tails : {0, 3}) {   // count-ok: TURNED's ends
                const uint8_t k[kKnobs] = {kOff, cutAt(tails), cutAt(cut), kNever};
                Hands y(k);
                while (y.step() < at) y.line();
                const int piece = kPieceSteps[cut];
                const auto wants = [&](const char* what, int i, int door) {   // step i of a hold plays this door's tram, home
                    const bool back = y.st().tails >> door & 1;
                    const int in = i % piece;
                    const uint16_t a = ride(y.slot, y.t);
                    const Read got = y.read();
                    CHECK(got.tram == door && got.at == (back ? piece - 1 - in : in) && got.back == back && got.twice == (cut == 3), "%s, CUT %d from step %d: step %d of the hold reads tram %c, %d", what, cut, at, i, 'A' + got.tram, got.at);
                    CHECK((a >> kRideHeldAt) == (piece < kBeatSteps && !in ? piece : 0), "%s: where a piece begins is said (%x)", what, a);
                };
                y.hold({5});
                for (int i = 0; i < 9; ++i) wants("one door", i, 5);
                y.hold({5, 2});
                for (int i = 0; i < 4 * piece; ++i) wants("two doors", i, i / piece % 2 ? 5 : 2);
                y.line();
                y.letGo();   // on a line: the turn that begins there has not
                const int left = piece == 1 ? 0 : piece - 1;
                for (int i = 0; i < left; ++i) wants("let go", i + 1, 2);
                for (int i = 0; i < kRideSteps; ++i) {
                    const int step = y.step(), door = doorOf(step);
                    const Read got = y.read();
                    CHECK(got.tram == door && !got.twice && got.at == (y.st().tails >> door & 1 ? 3 - step % 4 : step % 4), "then the clock's own door, where it would have been (step %d plays %c)", step, 'A' + got.tram);
                }
            }
    const uint8_t k[kKnobs] = {kOff, kOff, cutAt(2), kNever};
    for (int gone : {0, 1, kStep, kStep + 1}) {   // however short a press is, it plays; a turn that has begun is played out
        Hands y(k);
        while (y.step() < kRideSteps) y.line();
        y.hold({6});
        y.letGo(gone);
        int n = 0;
        while (n < kDoors && y.read().tram == 6) ++n;
        CHECK(n == (gone <= kStep ? 1 : 2), "held %d ticks at 1/16: %d steps", gone, n);
    }
}

void testHeldStays() {   // the yard leaves a held door alone, whatever the knobs do, and the page shows the tram that is heard
    uint32_t r = 5;
    const auto roll = [&](uint32_t n) { r = core::mix32(r + 0x9e3779b9u); return core::below(r, n); };
    for (int run = 0; run < 60; ++run) {
        const uint8_t k[kKnobs] = {kAll, 80, cutAt((int)roll(4)), 38};
        Hands y(k, roll(1u << 30), 0, run & 1 ? kAll : kOff);
        for (int i = 0; i < 8 + (int)roll(64); ++i) y.line();
        const int a = (int)roll(kDoors), b = (a + 1 + (int)roll(kDoors - 1)) % kDoors;
        const int wasA = tramAt(y.st().order, a), wasB = tramAt(y.st().order, b);
        y.hold({a, b});
        for (int i = 0; i < 200; ++i) {
            const Heard p = heard(y.st(), &y.slot.hand, y.t);
            const Read got = y.read();
            CHECK(p.held && (p.door == a || p.door == b) && got.tram == p.tram, "what the page is told is what is heard");
            CHECK(tramAt(y.st().order, a) == wasA && tramAt(y.st().order, b) == wasB, "a held door keeps its tram (run %d, step %d)", run, i);
            if (roll(9) == 0) y.knob[roll(kKnobs)] = (uint8_t)roll(128);
        }
    }
}

void testSwapKey() {
    for (int at = kRideSteps; at < 3 * kRideSteps; ++at) {   // SHUNT off: only the hand's swaps, each like with like, heard before it can go, and there until HOME
        const uint8_t k[kKnobs] = {kOff, kOff, 48, kNever};
        Hands y(k, (uint32_t)at);
        while (y.step() < at) y.line();
        y.press(kSwapKey);
        y.ticks(1);
        const uint32_t order = y.st().order;
        CHECK(awayFrom(order) == 2, "SWAP on step %d: %d trams are out of their doors", at, awayFrom(order));
        for (int d = 0; d < kDoors; ++d) CHECK(likeOf(tramAt(order, d)) == likeOf(d), "like with like");
        y.ticks(kStep - 1);
        for (int i = 0; i < 5 * kRideSteps; ++i) y.line();
        CHECK(y.st().order == order, "it stands");
        y.press(kHomeKey);
        for (int i = 0; i < 2 * kBeatSteps; ++i) y.line();
        CHECK(y.st().order == kHomeOrder, "until HOME");
    }
    uint32_t r = 9;
    const auto roll = [&](uint32_t n) { r = core::mix32(r + 0x9e3779b9u); return core::below(r, n); };
    int kept = 0;
    for (int run = 0; run < 200; ++run) {   // the yard at work: a swap by hand is heard before the yard moves either tram again
        const uint8_t k[kKnobs] = {(uint8_t)roll(128), kOff, 48, kHomeAt[1 + roll(4)]};
        Hands y(k, roll(1u << 30));
        for (int i = 0; i < 1 + (int)roll(120); ++i) y.line();
        const uint32_t was = y.st().order;
        y.press(kSwapKey);
        y.ticks(1);
        const uint32_t now = y.st().order;
        y.ticks(kStep - 1);
        uint8_t due = y.st().unheard;
        CHECK(now != was && __builtin_popcount(due) == 2, "SWAP swaps two");
        for (int i = 0; i < kRideSteps && due; ++i) {
            for (int d = 0; d < kDoors; ++d) if (due >> d & 1) { ++kept; CHECK(tramAt(y.st().order, d) == tramAt(now, d), "run %d: door %d's new tram goes before it was heard", run, d + 1); }
            const int door = doorAt(y.st(), y.t);
            y.line();
            due &= (uint8_t)~(1u << door);
        }
        CHECK(!due, "both are heard within a round");
    }
    CHECK(kept > 2000, "looked: %d", kept);
    for (int cut = 0; cut < 4; ++cut) {   // two doors held: those two trade, and what is heard goes on without a break; let go, they stand where they were put
        const uint8_t k[kKnobs] = {kOff, kOff, cutAt(cut), kNever};
        Hands y(k), plain(k);
        for (int i = 0; i < kRideSteps + 3; ++i) { y.line(); plain.line(); }
        y.hold({1, 4});
        plain.hold({1, 4});
        for (int i = 0; i < 24; ++i) {
            if (i == 9 || i == 14 || i == 17) y.press(kSwapKey);
            const Read a = y.read(), b = plain.read();
            CHECK(a.tram == b.tram && a.at == b.at, "CUT %d: SWAP with both held is not heard yet (step %d)", cut, i);
        }
        y.letGo();
        for (int i = 0; i < 2 * kRideSteps; ++i) y.line();
        CHECK(tramAt(y.st().order, 1) == 4 && tramAt(y.st().order, 4) == 1, "... they have traded");
    }
}

void testHomeKey() {   // whatever beat it is pressed on, the rest of the round is as written once the beats that were out are over, and the next one whole; then the yard goes on
    for (int at = 2 * kRideSteps; at < 3 * kRideSteps; ++at)
        for (int every : {2, 4}) {   // count-ok: HOME's stops
            const uint8_t k[kKnobs] = {kAll, kOff, 48, kHomeAt[every]};
            Hands y(k, (uint32_t)at);
            while (y.step() < at) y.line();
            y.press(kHomeKey);
            int plain = 0, i = 0;
            for (; i < 2 * kBeatSteps + 2; ++i) y.line();   // (the beat it was pressed on ends, and the next may have been read)
            while (plain < 8 * kRideSteps && !ride(y.slot, y.t)) { y.line(); ++plain; }
            const int end = at + 2 * kBeatSteps + 2 + plain, rounds = end / kRideSteps - at / kRideSteps;
            CHECK(rounds >= 2 && rounds <= 4, "HOME on step %d: as written until step %d", at, end);
        }
}

void testHandsAndCycle() {   // CYCLE brings the yard back, never the hand; and a press starts the loop again, with the swap in it
    const uint8_t k[kKnobs] = {kOff, kOff, cutAt(2), kNever};
    Hands y(k, 1, 0, 0, 4);
    for (int i = 0; i < 40; ++i) y.line();
    y.hold({3});
    for (int i = 0; i < 100; ++i) CHECK(y.read().tram == 3, "held over the loop's end (step %d)", i);
    y.letGo();
    y.line();
    y.press(kSwapKey);
    y.line();
    const uint32_t order = y.st().order;
    CHECK(order != kHomeOrder, "swapped");
    for (int i = 0; i < 20 * kRideSteps; ++i) { y.line(); CHECK(y.st().order == order, "the loop keeps the swap"); }
}

void testLights() {   // a door's light is its tram at home, turned over as it begins; the last two say what SWAP did and what HOME would do
    const uint8_t k[kKnobs] = {kOff, kOff, 48, kNever};
    Hands y(k);
    SlotView v;
    const auto now = [&] { view(y.slot, y.t, v); return kDesc.lights(v.state, {v.ran(), v.knobs, 0, 0, nullptr, 0, false, &v.hand}); };   // (as Ui::handLights)
    for (int i = 0; i < kRideSteps; ++i) y.line();
    y.ticks(2);
    CHECK(now() == (0xfe | 1 << kSwapKey), "all home, door 1 plays: %x", now());
    y.ticks(kStep);
    CHECK(now() == (0xff | 1 << kSwapKey), "... it is on again: %x", now());
    y.press(kSwapKey);
    y.ticks(1);
    CHECK((now() & 1 << kSwapKey) == 0 && (now() & 1 << kHomeKey) && __builtin_popcount(now() & 0xff) == 6, "SWAP: its light goes out, two doors' and HOME's say so: %x", now());
    y.ticks(kStep + 1);
    CHECK(now() & 1 << kSwapKey, "... for a moment");
    y.ticks(kStep - (int)(y.t % kStep));
    y.hold({7});
    y.ticks(1);
    CHECK(!(now() & 1 << 7) == (tramAt(y.st().order, 7) == 7), "a held door's light turns over with its pieces: %x", now());
}

// The page, at every tick of a round and from garbled copies: it stays inside its list, and what the picture says is in it
void testFace(const std::string& art) {
    std::ifstream f(art + "switchyard_cast.nbd", std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    gfx::Backdrop cast;
    CHECK(gfx::Backdrop::parse(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), cast), "the depot's figures can be read");
    alignas(8) static uint8_t arena[gfx::kFrameArenaBytes];
    static uint16_t strip[gfx::kWidth * 20];
    gfx::Canvas c(arena, sizeof arena);
    size_t most = 0, small = 0;
    const auto frame = [&](const State& s, const uint8_t* knobs, bool plays) {
        FaceIn in{};
        in.st = &s;
        in.knobs = knobs;
        in.channel = kNoChannel;
        in.cast = &cast;
        in.loud = UINT8_MAX;
        in.plays = plays;
        c.begin(0);
        face(in, c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
        CHECK(!c.overflowed(), "the page fits its list");
        most = c.used() > most ? c.used() : most;
        for (int y = 0; y < gfx::kHeight; y += 20) c.raster(strip, y, 20);
        c.begin(0);
        draw(&s, c, WorldRect{300, 100, 360, 340}, 0xF0A030);
        small = c.used() > small ? c.used() : small;
    };
    const uint8_t knobs[kKnobs] = {kAll, kAll, kAll, kNever};
    Yard y(knobs, kSeed[0]);
    for (int line = 0; line < 2 * kRound / kStep; ++line) {
        y.line();
        frame(stateOf(y.slot), knobs, true);
    }
    for (int fill = 0; fill <= UINT8_MAX; fill += 15) {   // count-ok: garbled copies
        State s;
        memset(&s, fill, sizeof s);
        const uint8_t far[kKnobs] = {(uint8_t)fill, (uint8_t)fill, (uint8_t)fill, (uint8_t)fill};
        for (const bool plays : {false, true}) frame(s, far, plays);
    }
    printf("page: %d bytes of display list at most, the small one %d\n", (int)most, (int)small);
}
}   // namespace

int main() {
    CHECK(find(core::unit::Switchyard) == &kDesc && kDesc.ride && !kDesc.channels, "it is in the registry, and lanes can ride it");
    CHECK(kDesc.why(kPreset[0].knobs, 0, 0) && !kDesc.why(kPreset[0].knobs, kNoChannel, 0), "a lane that plays it, where it should ride it, is told that it makes no hits");
    testHome();
    testShownIsHeard();
    testByItself();
    testHomeRounds();
    testAnswers();
    testSettled();
    testCycle();
    testMischief();
    testStart();
    testGarbled();
    testHeld();
    testHeldStays();
    testSwapKey();
    testHomeKey();
    testHandsAndCycle();
    testLights();
    testGroove();
    const std::string here = __FILE__;
    testGoldens(here.substr(0, here.find_last_of('/') + 1) + "golden/switchyard_orders.golden");
    testFace(here.substr(0, here.find_last_of('/') + 1) + "../board/backdrops/");
    printf("switchyard: %s (%d bytes of state)\n", g_fail ? "FAIL" : "ok", (int)sizeof(State));
    return g_fail ? 1 : 0;
}
