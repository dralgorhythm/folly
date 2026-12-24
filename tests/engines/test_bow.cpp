// Host tests for the Bow engine (firmware/src/engines/Bow.cpp). The sound bounds (kBounds) come before the goldens; the render goldens may only
// be pinned inside them.
//   tests/build/engines_test_bow                          check
//   DBOY_UPDATE_GOLDEN=1 tests/build/engines_test_bow     rewrite tests/engines/golden/bow_*.wav (a change that MEANS to change the sound:
//                                                         add a line to the change manifest)
#include <algorithm>
#include <cstdlib>

#include "../core/IdList.h"
#include "EngineHost.h"
#include "Measure.h"
#include "engines/Bow.h"
#include "engines/Registry.h"

using namespace engines;
using namespace engines::bow;
using engines::bow::kDesc;
using engines::bow::kPresets;
using engines::bow::kPresetCount;

struct Values {   // the defaults, steady, with a few set
    int16_t v[bow::kParams];
    Values(std::initializer_list<std::pair<int, int>> set) {
        for (int i = 0; i < bow::kParams; ++i) v[i] = kDesc.params[i].def;
        v[VIBRATO] = 0; v[ATTACK] = 5; v[AIR] = 100; v[VEL_PRESS] = 0;
        for (const auto& s : set) v[s.first] = (int16_t)s.second;
    }
};
static void strike(enginehost::Lane& L, int note, uint8_t vel = 127, uint16_t gate = 96) {
    NoteEvent ev{};
    ev.lane = L.lane; ev.step = core::kNoStep; ev.note = (int8_t)note; ev.vel = vel; ev.ratchet = 1; ev.gate = gate;
    kDesc.start(L.voice, L.patch, ev, L.ctx);
}
static std::vector<float> held(const Values& p, int note, double msLong) {
    enginehost::Lane L(kDesc, p.v);
    strike(L, note);
    std::vector<float> x((size_t)ms(msLong), 0.0f);
    L.render(x.data(), (int)x.size());
    return x;
}
static double hzOf(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }
// How much n samples from `a` are like themselves `lag` samples later, -1 to 1.
static double alike(const std::vector<float>& x, int a, int n, double lag) {
    const int whole = (int)lag;
    const double f = lag - whole;
    double xy = 0, xx = 0, yy = 0;
    for (int k = a; k < a + n; ++k) {
        const double y = x[(size_t)(k + whole)] * (1 - f) + x[(size_t)(k + whole + 1)] * f, v = x[(size_t)k];
        xy += v * y; xx += v * v; yy += y * y;
    }
    return xy / std::sqrt(xx * yy + 1e-30);
}
// Cents off `hz`, by the lag of a few periods at which the sound is most like itself, within a semitone; 999: like itself at none.
static double centsOff(const std::vector<float>& x, int a, double hz) {
    const double period = kSr / hz, turns = std::fmax(1.0, std::floor(400.0 / period));
    double best = 0.5, at = 999;
    for (double c = -99; c <= 99; c += 1.5) {
        const double r = alike(x, a, 4000, turns * period * std::pow(2.0, -c / 1200.0));
        if (r > best) { best = r; at = c; }
    }
    return at;
}
static double rms(const std::vector<float>& x, int a, int n) {
    double e = 0;
    for (int i = a; i < a + n; ++i) e += (double)x[(size_t)i] * x[(size_t)i];
    return std::sqrt(e / n);
}

struct Bound {
    const char* name;
    double peakLo, peakHi;     // dBFS at velocity 127, as a one-shot
    double centLo, centHi;     // Hz, power-weighted, first 200 ms
    double decayLo, decayHi;   // ms to -60 dB
};
static const Bound kBounds[] = {
    {"CELLO", -12, -1, 150, 1500, 1200, 1900},
    {"GROWL", -12, -1,  80, 1200,  250,  400},
    {"REED",  -12, -1, 200, 2000,  750, 1100},
    {"FLUTE", -14, -1, 350, 1600, 1000, 1500},
};

static void testDescriptor() {
    CHECK(engines::find(core::unit::Bow) == &kDesc);
    checkDescriptor(kDesc);
    CHECK(kDesc.nParams == bow::kParams);
    CHECK((kDesc.flags & kOneObject) && (kDesc.flags & kMono) && (kDesc.flags & kBends) && !(kDesc.flags & kDecaysHeld) && kDesc.arenaBytes == bow::kArenaBytes);
    for (int i = 0; i < kPresetCount; ++i)
        for (int k = 0; k < kDesc.nParams; ++k) CHECK(kDesc.params[k].lo <= kPresets[i].v[k] && kPresets[i].v[k] <= kDesc.params[k].hi);
    std::vector<IdRow> r;
    for (int i = 0; i < kDesc.nParams; ++i) {
        std::string name = kDesc.params[i].name;
        for (char& c : name) if (c == ' ') c = '_';
        r.push_back({"bow." + std::to_string(i), name});
    }
    const std::string e = checkIdList(here() + "/../core/ids/bow.ids", r);
    if (!e.empty()) std::printf("FAIL %s\n", e.c_str());
    CHECK(e.empty());
}

static void testPreset(const Bound& b, bool update) {
    const int16_t* v = presetValues(kDesc, b.name);
    CHECK(v != nullptr);
    if (!v) return;
    const std::vector<float> x = enginehost::hitOnce(kDesc, v, ms(4000));
    enginehost::Lane L(kDesc, v);
    const double tail = kDesc.tail(L.patch);
    int at = 0;
    const double peak = lineDb(peakOf(x, &at)), cent = centroid(x, ms(200)), dec = decay60(x);
    std::printf("  %-6s peak %6.2f dBFS at %5.0f ms  centroid %6.0f Hz  decay %5.0f ms (descriptor %5.0f)  %.2f u\n", b.name, peak, at * 1000.0 / kSr, cent, dec * 1000, tail * 1000,
                kDesc.cost(L.patch));
    CHECK_IN(peak, b.peakLo, b.peakHi, "peak dBFS");
    CHECK_IN(cent, b.centLo, b.centHi, "centroid Hz");
    CHECK_IN(dec * 1000.0, b.decayLo, b.decayHi, "decay ms");
    CHECK_IN(dec, 0.9 * tail, 1.1 * tail, "decay against the descriptor");
    checkHit(kDesc, v, x, dec, tail, 1.5f);
    std::string file = std::string("bow_") + b.name;
    for (char& c : file) c = (char)std::tolower((unsigned char)c);
    checkGolden(file, x, tail, update);
}

// Every hand plays the note it is asked for, over five octaves and all of what PRESS, PLACE and BRIGHT can do: in tune, on the note and not its octave,
// speaking, and loud enough. This is what a driven string gets wrong first.
static void testPlays() {
    const char* const names[] = {"BOW", "REED", "FLUTE"};
    for (int hand = 0; hand < kHands; ++hand) {
        double off = 0, slow = 0, least = 0, most = -100;
        for (int note : {36, 43, 48, 55, 60, 67, 72, 79, 84, 91})
            for (int press : {0, 300, 600, 1000})
                for (int place : {0, 300, 600, 1000})
                    for (int bright : {0, 500, 1000}) {
                        const std::vector<float> x = held(Values({{HAND, hand}, {PRESS, press}, {PLACE, place}, {BRIGHT, bright}}), note, 1000);
                        const double period = kSr / hzOf(note), c = std::fabs(centsOff(x, 30000, hzOf(note)));
                        const double whole = alike(x, 30000, 4000, period), half = alike(x, 30000, 4000, period / 2), third = alike(x, 30000, 4000, period / 3);
                        const double loud = rms(x, 22050, 20000), db = dbfs(loud);
                        CHECK_IN(c, 0, hand == kFlute ? 17 : 13, "cents off the note");
                        CHECK(half < 0.8 * whole && third < 0.8 * whole);   // the note, not a harmonic of it
                        CHECK(allClean(x) && peakOf(x) < 1.0);
                        off = std::fmax(off, c); least = std::fmin(least, db); most = std::fmax(most, db);
                        int said = -1;   // the first period (or 5 ms) within 6 dB of what the note comes to
                        const int span = std::max(220, (int)period);
                        for (int i = 0; said < 0 && i + span < 22050; i += 110) if (rms(x, i, span) > 0.5 * loud) said = i;
                        CHECK(said >= 0);
                        slow = std::fmax(slow, said * 1000.0 / kSr);
                    }
        std::printf("  %-5s at most %4.1f cents off, speaks within %3.0f ms, %5.1f to %5.1f dBFS RMS\n", names[hand], off, slow, least, most);
        CHECK_IN(slow, 0, hand == kBow ? 160 : 25, "ms until it speaks");   // (the bow's slowest: pressed hard, far from its bridge)
        CHECK_IN(least, -26, 0, "the quietest setting, dBFS");
    }
}

// What a hand does, heard: each knob moves the tone its way, and VIBRATO waits before it comes in.
static void testHands() {
    const auto bright = [](std::initializer_list<std::pair<int, int>> set) { return centroid(held(Values(set), 48, 600), ms(600), true); };
    CHECK(bright({{BRIGHT, 900}}) > 1.3 * bright({{BRIGHT, 200}}));
    CHECK(bright({{PLACE, 0}}) > 1.05 * bright({{PLACE, 1000}}) || bright({{PLACE, 0}}) < 0.95 * bright({{PLACE, 1000}}));
    for (int hand = 0; hand < kHands; ++hand) {
        const Values dry({{HAND, hand}, {AIR, 0}}), wet({{HAND, hand}, {AIR, 1000}});
        const std::vector<float> a = held(dry, 60, 1000), b = held(wet, 60, 1000);
        const double p = kSr / hzOf(60);
        CHECK_IN(alike(a, 30000, 4000, p), 0.99, 1.0001, "AIR 0: one period like the next");
        CHECK_IN(alike(b, 30000, 4000, p), 0.2, 0.985, "AIR at its most: the periods differ, and the note is still there");
    }
    const std::vector<float> v = held(Values({{VIBRATO, 1000}, {AIR, 0}, {SPEED, 500}}), 69, 2000);
    double lo = 99, hi = -99, early = 0;
    for (int at = ms(1200); at < ms(1700); at += ms(10)) { const double c = centsOff(v, at, 440.0); lo = std::fmin(lo, c); hi = std::fmax(hi, c); }
    for (int at = ms(60); at < ms(120); at += ms(20)) early = std::fmax(early, std::fabs(centsOff(v, at, 440.0)));
    CHECK_IN(hi - lo, 30, 125, "VIBRATO at its most, cents from end to end over a tenth of a second");
    CHECK_IN(early, 0, 12, "cents off before vibrato comes in");
}

// A line on one string: GLIDE slides, without it the note is there at once, and neither clicks. Under its longest string a note sounds an octave up.
static void testLines() {
    for (int hand = 0; hand < kHands; ++hand)
        for (int glide : {0, 60, 400}) {
            const Values p({{HAND, hand}, {GLIDE, glide}});
            enginehost::Lane L(kDesc, p.v);
            std::vector<float> x((size_t)ms(3000), 0.0f);
            const int notes[] = {48, 60, 55, 72, 36, 84};
            for (int k = 0; k < 6; ++k) { strike(L, notes[k]); L.render(x.data() + k * ms(500), ms(500)); }
            CHECK(allClean(x));
            CHECK_IN(lineDb(peakOf(x)), -30, -0.3, "a line's peak, dBFS");
            double still = 0;
            for (int n : notes) still = std::fmax(still, maxJump(held(p, n, 500), ms(5), ms(500)));
            CHECK_IN(maxJump(x, 1, (int)x.size()) / still, 0, 2.0, "a line's largest step against its notes' own");
            for (int k = 0; k < 6 && glide < 400; ++k) CHECK_IN(std::fabs(centsOff(x, k * ms(500) + ms(380), hzOf(notes[k]))), 0, 17, "a line's note, cents off");
        }
    CHECK_IN(std::fabs(centsOff(held(Values({}), 24, 1200), 40000, hzOf(36))), 0, 10, "C1 on the bow sounds C2, cents off");
}

// HAND turned under a held note, each to each: the new hand plays the note on as it would have from its start, no louder on the way, and the next note speaks.
// (The bow's string, left for a pipe to blow, once grew until the lane was silent for good.)
static void testTurned() {
    for (int from = 0; from < kHands; ++from)
        for (int to = 0; to < kHands; ++to)
            for (int note : {29, 36, 48, 60, 84})
                for (int attack : {5, 400})
                    for (int press : {0, 1000}) {
                        if (from == to) continue;
                        const Values a({{HAND, from}, {PRESS, press}, {ATTACK, attack}}), b({{HAND, to}, {PRESS, press}, {ATTACK, attack}});
                        const std::vector<float> was = held(a, note, 1000), own = held(Values({{HAND, to}, {PRESS, press}}), note, 1000);
                        enginehost::Lane L(kDesc, a.v);
                        std::vector<float> x((size_t)ms(2000), 0.0f);
                        strike(L, note);
                        L.render(x.data(), ms(700));
                        kDesc.compile(b.v, L.ctx, L.patch);
                        L.render(x.data() + ms(700), ms(700));
                        strike(L, note);
                        L.render(x.data() + ms(1400), ms(600));
                        const double loud = rms(own, ms(600), ms(300));
                        CHECK(allClean(x));
                        CHECK_IN(peakOf(x) / std::fmax(peakOf(was), peakOf(own)), 0, 1.4, "HAND turned: the peak against either hand's own");
                        CHECK_IN(maxJump(x, ms(690), ms(760)) / std::fmax(maxJump(was, 1, ms(1000)), maxJump(own, 1, ms(1000))), 0, 1.15, "HAND turned: the largest step against either hand's own");
                        CHECK_IN(rms(x, ms(800), ms(50)) / loud, 0.6, 1.45, "HAND turned: as loud as its own within 100 ms");
                        CHECK_IN(rms(x, ms(1100), ms(300)) / loud, 0.65, 1.45, "HAND turned: as loud as its own");
                        CHECK_IN(rms(x, ms(1900), ms(100)) / loud, 0.6, 1.45, "HAND turned: the next note");
                        if (note >= 36) CHECK_IN(std::fabs(centsOff(x, ms(1100), hzOf(note))), 0, 17, "HAND turned: cents off the note");
                    }
}

// A held note stays, a released one goes in RELEASE, and a lane with no arena is silent.
static void testStroke() {
    const Values p({{SUSTAIN, 700}, {DECAY, 100}, {RELEASE, 200}});
    enginehost::Lane L(kDesc, p.v);
    strike(L, 48);
    std::vector<float> x((size_t)ms(1000), 0.0f), y((size_t)ms(400), 0.0f);
    L.render(x.data(), (int)x.size());
    CHECK(rms(x, ms(700), ms(200)) > 0.02);
    kDesc.release(L.voice);
    const uint32_t alive = L.render(y.data(), (int)y.size());
    CHECK(!alive);
    CHECK_IN(rms(y, ms(180), ms(20)) / rms(x, ms(700), ms(200)), 0, 0.01, "RELEASE 200 ms: what is left of the note");
    enginehost::Lane none(kDesc, p.v);
    none.ctx.arena = nullptr;
    kDesc.compile(p.v, none.ctx, none.patch);
    CHECK(peakOf(enginehost::play(none, {{0, 127, 60}}, ms(20))) == 0.0);
}

int main() {
    const char* u = std::getenv("DBOY_UPDATE_GOLDEN");
    const bool update = u && *u && *u != '0';
    testDescriptor();
    std::printf("Bow presets (velocity 127, COLOUR neutral):\n");
    for (const Bound& b : kBounds) testPreset(b, update);
    testPlays();
    testHands();
    testLines();
    testTurned();
    testStroke();
    std::printf("bow: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
