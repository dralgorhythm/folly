// SWITCHYARD (#1612): the promises of the trial Jordan picked, on the kernel. What the page shows is what is heard; beat 1 stays and like swaps with
// like; no order comes twice in a row; home is home; a turned knob answers at once; what a step plays is settled before the sequencer asks. Then
// what every World holds: exact CYCLE loops, MISCHIEF as the only noise, a garbled copy, and goldens per preset x 3 seeds x 16 bars.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fstream>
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
struct Heard { std::string text; int order[kDoors]; };
std::vector<Heard> rounds(Yard& y, int n) {
    std::vector<Heard> all;
    for (int r = 0; r < n; ++r) {
        Heard h;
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
bool isHome(const Heard& h) { for (int d = 0; d < kDoors; ++d) if (h.order[d] != d) return false; return true; }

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
        for (const Heard& h : rounds(y, 64)) {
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
        const std::vector<Heard> all = rounds(y, 33);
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
            const std::vector<Heard> all = rounds(y, 2 * bars), twin = rounds(again, 2 * bars);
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
        for (const Heard& h : rounds(y, 128)) {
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
                const Heard h = rounds(y, 1)[0];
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
            for (const Heard& h : rounds(y, bounds::kRounds)) now += " " + h.text;
            now += "\n";
        }
    if (getenv("DBOY_UPDATE_GOLDEN")) { std::ofstream(path) << now; return; }
    std::ifstream f(path);
    const std::string want((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    CHECK(now == want, "orders differ from %s; got:\n%s", path.c_str(), now.c_str());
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
    testGroove();
    const std::string here = __FILE__;
    testGoldens(here.substr(0, here.find_last_of('/') + 1) + "golden/switchyard_orders.golden");
    testFace(here.substr(0, here.find_last_of('/') + 1) + "../../content/art/");
    printf("switchyard: %s (%d bytes of state)\n", g_fail ? "FAIL" : "ok", (int)sizeof(State));
    return g_fail ? 1 : 0;
}
