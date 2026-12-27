// Host tests for the Modal engine (firmware/src/engines/Modal.cpp) and the shared exciter (engines/Exciter.h). The sound bounds are committed
// before the goldens (kBounds); the render goldens may only be pinned inside them.
//   tests/build/engines/modal_test                          check
//   DBOY_UPDATE_GOLDEN=1 tests/build/engines/modal_test     rewrite tests/engines/golden/modal_*.wav (a change that MEANS to change the sound:
//                                                           say why in the pull request)
#include <algorithm>
#include <cstdlib>
#include <tuple>
#include <unistd.h>

#include "../core/IdList.h"
#include "EngineHost.h"
#include "Measure.h"
#include "StrikeKnobs.h"
#include "engines/Exciter.h"
#include "engines/Modal.h"
#include "engines/Registry.h"

using namespace engines;

// The strongest spectral peaks (local maxima over +-3 bins) in [loHz, hiHz), strongest first, over the first n samples.
static std::vector<double> peaksHz(const std::vector<float>& x, int n, double loHz, double hiHz, int count) {
    const Spectrum s = spectrum(x, n);
    std::vector<std::pair<double, double>> pk;
    for (size_t i = 3; i + 3 < s.mag.size(); ++i) {
        const double f = (double)i * s.hzPerBin;
        if (f < loHz || f >= hiHz) continue;
        bool top = true;
        for (size_t j = i - 3; j <= i + 3 && top; ++j) if (j != i && s.mag[j] >= s.mag[i]) top = false;
        if (top) pk.push_back({s.mag[i], f});
    }
    std::sort(pk.begin(), pk.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<double> out;
    for (int i = 0; i < count && i < (int)pk.size(); ++i) out.push_back(pk[(size_t)i].second);
    return out;
}
static double cents(double a, double b) { return 1200.0 * std::log2(a / b); }
static double hzOf(int16_t tune) { return 440.0 * std::pow(2.0, (tune * 0.1 - 69.0) / 12.0); }

struct Bound {
    const char* name;
    double peakLo, peakHi;     // dBFS at velocity 127
    double centLo, centHi;     // Hz, power-weighted, first 200 ms
    double pitchLo, pitchHi;   // Hz, the strongest spectral peak over the first 500 ms (0: not bounded)
    double decayLo, decayHi;   // ms to -60 dB
    double peakMs;             // the peak lands within this many ms of the hit
};
static const Bound kBounds[] = {
    {"TOM",     -8,   -0.5, 100,  600,  80,  250,  200,  800, 5},
    {"CONGA",   -8,   -0.5, 150, 1200, 150,  450,  150,  600, 5},
    {"WOOD",    -10,  -0.5, 600, 3000,   0,    0,   40,  250, 3},
    {"MARIMBA", -10,  -0.5, 200, 1500,   0,    0,  500, 1500, 5},
    {"BELL",    -12,  -1,   300, 3000,   0,    0, 1000, 1900, 5},
};

static float tailOf(const int16_t* v) {
    alignas(16) unsigned char patch[cap::kPatchBytes];
    HitCtx ctx{kSr, nullptr, nullptr, nullptr};
    modal::kDesc.compile(v, ctx, patch);
    return modal::kDesc.tail(patch);
}
static std::string fileName(const char* preset) {
    std::string n = std::string("modal_") + preset;
    for (char& c : n) c = c == ' ' ? '_' : (char)std::tolower((unsigned char)c);
    return n;
}
static std::vector<float> hitWith(const int16_t* v, int n, std::initializer_list<std::pair<int, float>> listens, int8_t note = 60) {
    enginehost::Lane L(modal::kDesc, v);
    for (const auto& p : listens) L.mod.listen[p.first] = p.second;
    return enginehost::play(L, {{0, 127, note}}, n);
}

static void testRegistry() {
    CHECK(engines::find(core::unit::Modal) == &modal::kDesc);
    for (int i = 0; i < engines::count(); ++i)
        for (int j = i + 1; j < engines::count(); ++j) CHECK(engines::at(i)->id != engines::at(j)->id);
}

static void testDescriptor() {
    const EngineDesc& d = modal::kDesc;
    checkDescriptor(d);
    CHECK(d.nParams == modal::kParams);
    CHECK((d.flags & kOneObject) && (d.flags & kMono) && d.arenaBytes == 0);
    // design §4: a body's structure is sampled per hit, never smooth
    for (const ListenPoint& p : d.listen) CHECK(!p.name || !(p.modes & kSmooth));
    for (int i = 0; i < modal::kPresetCount; ++i)
        for (int k = 0; k < d.nParams; ++k) CHECK(d.params[k].lo <= modal::kPresets[i].v[k] && modal::kPresets[i].v[k] <= d.params[k].hi);
}

static void testPreset(const Bound& b, bool update) {
    const int16_t* pr = presetValues(modal::kDesc, b.name);
    CHECK(pr != nullptr);
    if (!pr) return;
    const int16_t* v = pr;
    const std::vector<float> x = enginehost::hitOnce(modal::kDesc, v, ms(3000));
    const double tail = tailOf(v);
    int at = 0;
    const double peak = lineDb(peakOf(x, &at)), cent = centroid(x, ms(200)), dec = decay60(x);
    const std::vector<double> pk = peaksHz(x, ms(500), 30, 20000, 1);
    std::printf("  %-8s peak %6.2f dBFS at %5.2f ms  centroid %6.0f Hz  strongest %6.0f Hz  decay %5.0f ms (descriptor %5.0f)\n", b.name, peak,
                at * 1000.0 / kSr, cent, pk.empty() ? 0.0 : pk[0], dec * 1000, tail * 1000);
    CHECK_IN(peak, b.peakLo, b.peakHi, "peak dBFS");
    CHECK_IN(at * 1000.0 / kSr, 0, b.peakMs, "ms to the peak");
    CHECK_IN(cent, b.centLo, b.centHi, "centroid Hz");
    CHECK_IN(dec * 1000.0, b.decayLo, b.decayHi, "decay ms");
    CHECK_IN(dec, 0.9 * tail, 1.1 * tail, "decay against the descriptor");
    if (b.pitchHi > 0) CHECK(!pk.empty() && pk[0] >= b.pitchLo && pk[0] <= b.pitchHi);
    if (std::strcmp(b.name, "MARIMBA") == 0) {   // the bar is tuned: its strongest peak is the note, and note +12 moves it an octave
        const double tuned = hzOf(v[modal::TUNE]);
        CHECK(!pk.empty() && std::fabs(cents(pk[0], tuned)) <= 50);
        enginehost::Lane up(modal::kDesc, v);
        const std::vector<double> p2 = peaksHz(enginehost::play(up, {{0, 127, 72}}, ms(500)), ms(500), 30, 20000, 1);
        CHECK(!p2.empty() && std::fabs(cents(p2[0], 2 * tuned)) <= 50);
    }
    checkHit(modal::kDesc, v, x, dec, tail, 1.5f);
    // MODAL_DUMP=prefix: the raw float render of each preset, for comparing the host's with the WASM build's
    if (const char* dump = std::getenv("MODAL_DUMP")) {
        if (FILE* f = std::fopen((std::string(dump) + "_" + fileName(b.name) + ".f32").c_str(), "wb")) { std::fwrite(x.data(), sizeof(float), x.size(), f); std::fclose(f); }
    }
    checkGolden(fileName(b.name), x, tail, update);
}

// The TOM's bend: the pitch starts above where it settles.
static void testBend() {
    // measured on one pitch (STRETCH 0 puts every mode on TUNE), where zero crossings read the pitch alone
    int16_t v[modal::kParams];
    std::memcpy(v, presetValues(modal::kDesc, "TOM"), sizeof v);
    v[modal::STRETCH] = 0;
    const std::vector<float> x = enginehost::hitOnce(modal::kDesc, v, ms(500));
    const double early = pitchHz(x, 0.002, 0.030), late = pitchHz(x, 0.200, 0.400);
    std::printf("  TOM pitch %.0f Hz in the first 30 ms, %.0f Hz from 200 ms\n", early, late);
    CHECK(early > late * std::pow(2.0, 0.5 / 12.0));   // at least half a semitone of drop
    CHECK_IN(late, 80, 250, "TOM settled pitch Hz");
    v[modal::BEND] = 0;
    const std::vector<float> y = enginehost::hitOnce(modal::kDesc, v, ms(500));
    // the late window sits inside the tail: a hit ends at -60 dB (engines/EngineDsp.h kTailEnd), ~350 ms for this TOM
    CHECK(std::fabs(cents(pitchHz(y, 0.002, 0.030), pitchHz(y, 0.150, 0.300))) < 25);
}

// Every listen point moves what it names, is sampled per hit (moving it mid-hit changes nothing), and is clean at the ends of its range.
// A value from outside its knob's range must not hold the audio block for ever (a write torn by a kit landing can leave an engine one that
// another engine's knob could hold). BEND far over its two octaves made the body turn faster than RISE's search for its rubs could count:
// these three sounds, each from a song played with such values, never came back from their first hit. A hit that does not return is ended
// by the clock, and the test with it.
static void testRiseEnds() {
    static const int16_t kNeverEnded[][modal::kParams] = {
        {850, -52, 4, 144, 2, 500, 500, 110, 0, 36, 3050, 1000, 0, 193, 677, 168},
        {650, 0, 0, 0, 1, 0, 0, 266, 508, 301, 6645, 30, 2, 80, 399, 0},
        {550, 60, 8, 200, 4, 600, 1000, 3200, 150, 400, 8000, 60, 0, 135, 0, 0},
    };
    alarm(60);
    for (const auto& v : kNeverEnded) CHECK(enginehost::hitOnce(modal::kDesc, v, ms(100)).size() == (size_t)ms(100));
    int16_t v[modal::kParams];
    std::memcpy(v, presetValues(modal::kDesc, "WOOD"), sizeof v);
    v[modal::RISE] = 200;
    for (const int bend : {241, 2400, 32767, -32768}) {   // (just past its range, and the ends of what a value can hold)
        v[modal::BEND] = (int16_t)bend;
        CHECK(enginehost::hitOnce(modal::kDesc, v, ms(100)).size() == (size_t)ms(100));
    }
    // ... and the search itself: a turn of no length, of less than none, of none at all, and one too short to count to. Its rubs then come a
    // pulse's width apart, and a turn a body can have is counted as it always was.
    exciter::Patch p;
    exciter::compile({500, 150, 10, 300, 0, 200, 0, 0}, kSr, p);
    for (const float period : {0.0f, -3.0f, std::nanf(""), 1e-9f, 1.0f / 2048.0f}) {
        exciter::State s{};
        exciter::strike(s, p, 1.0f, 0.0f, 0.0f, 0);
        exciter::rub(s, p, period, 0.3f);
        CHECK(s.turns == 1.0f && s.step >= s.w && s.step >= (float)lean::kCtl && std::isfinite(s.step));
    }
    for (const float period : {1.0f / 1024.0f, 0.37f, 2.5f, 90.0f}) {
        exciter::State s{};
        exciter::strike(s, p, 1.0f, 0.0f, 0.0f, 0);
        exciter::rub(s, p, period, 0.3f);
        float turns = 1.0f;
        while (turns * period < s.w || turns * period < (float)lean::kCtl) turns += 1.0f;
        CHECK(s.turns == turns && s.step == turns * period);
    }
    alarm(0);
}

static void testListens() {
    const int16_t* tom = presetValues(modal::kDesc, "TOM");
    const double d0 = decay60(enginehost::hitOnce(modal::kDesc, tom, ms(3000)));
    CHECK(decay60(hitWith(tom, ms(3000), {{0, -1.0f}})) < 0.35 * d0);       // DECAY -1: a quarter
    CHECK(decay60(hitWith(tom, ms(3000), {{0, 0.5f}})) > 1.5 * d0);         // DECAY +0.5: twice
    const double c0 = centroid(enginehost::hitOnce(modal::kDesc, tom, ms(200)), ms(200));
    CHECK(centroid(hitWith(tom, ms(200), {{1, 1.0f}}), ms(200)) > 1.1 * c0);  // POSITION to the edge: thinner
    CHECK(centroid(hitWith(tom, ms(200), {{2, 1.0f}}), ms(200)) > 1.1 * c0);  // HARDNESS up: brighter
    CHECK(centroid(hitWith(tom, ms(200), {{2, -1.0f}}), ms(200)) < 0.9 * c0); // HARDNESS down: darker
    const int16_t* mar = presetValues(modal::kDesc, "MARIMBA");
    const std::vector<double> up = peaksHz(hitWith(mar, ms(500), {{3, 1.0f}}), ms(500), 30, 20000, 1);
    CHECK(!up.empty() && std::fabs(cents(up[0], 2 * hzOf(mar[modal::TUNE]))) <= 50);   // TUNE +1: an octave
    // per hit: a listen that moves after the hit's first render leaves that hit as it was
    {
        enginehost::Lane L(modal::kDesc, tom);
        L.strike(127);
        std::vector<float> y((size_t)ms(400), 0.0f);
        L.render(y.data(), enginehost::kSeg);
        for (float& p : L.mod.listen) p = 1.0f;
        L.render(y.data() + enginehost::kSeg, (int)y.size() - enginehost::kSeg);
        const std::vector<float> x = enginehost::hitOnce(modal::kDesc, tom, (int)y.size());
        CHECK(std::memcmp(x.data(), y.data(), y.size() * sizeof(float)) == 0);
    }
    for (float e : {-1.0f, 1.0f})
        for (int p = 0; p < modal::kPresetCount; ++p) {
            enginehost::Lane L(modal::kDesc, modal::kPresets[p].v);
            for (int i = 0; i < 4; ++i) L.mod.listen[i] = e;   // (BOUNCE brings more hits, each on the last one's ring: StrikeKnobs.h bounds those)
            const std::vector<float> y = enginehost::play(L, {{0, 127, 60}, {ms(100), 127, 96}}, ms(600));
            CHECK(allClean(y));
            CHECK_IN(peakOf(y), 0, 1.0, "peak with every other listen at an end");
        }
}

// A re-strike adds to the body that is still ringing (no declick, no cut), and the level stays bounded under a fast roll.
static void testRestrike() {
    for (int p = 0; p < modal::kPresetCount; ++p) {
        const int16_t* v = modal::kPresets[p].v;
        const std::vector<float> one = enginehost::hitOnce(modal::kDesc, v, ms(1000));
        const int step = (int)std::lround(60.0 / 140.0 / 4.0 * kSr);
        std::vector<enginehost::Hit> hits;
        for (int k = 0; k < 16; ++k) hits.push_back({k * step, 127, 60});
        enginehost::Lane L(modal::kDesc, v);
        const std::vector<float> roll = enginehost::play(L, hits, step * 17);
        CHECK(allClean(roll));
        CHECK_IN(peakOf(roll) / peakOf(one), 0.9, 2.0, "roll peak over a single hit's");
        CHECK_IN(lineDb(peakOf(roll)), -120, -0.3, "roll peak dBFS (no clipping in a roll)");
        // the body keeps ringing: just before the second hit, the roll equals the single hit
        CHECK(std::memcmp(roll.data(), one.data(), (size_t)step * sizeof(float)) == 0);
    }
    // a re-strike that locks a higher TUNE (fewer modes under Nyquist) lets the old upper modes ring out cleanly
    int16_t lo[modal::kParams], hi[modal::kParams];
    std::memcpy(lo, presetValues(modal::kDesc, "BELL"), sizeof lo);
    std::memcpy(hi, lo, sizeof hi);
    hi[modal::TUNE] = 1150;
    enginehost::Lane L(modal::kDesc, lo);
    std::vector<float> y((size_t)ms(600), 0.0f);
    L.strike(127);
    L.render(y.data(), ms(100));
    modal::kDesc.compile(hi, L.ctx, L.patch);
    L.strike(127);
    L.render(y.data() + ms(100), (int)y.size() - ms(100));
    CHECK(allClean(y));
}

// Shed rungs lower cost() and stay clean; the cost model sits under the gate; two lanes' noise differs; stretch 0 is one pitch.
static void testShedAndLanes() {
    for (int p = 0; p < modal::kPresetCount; ++p) {
        enginehost::Lane L(modal::kDesc, modal::kPresets[p].v);
        const float before = modal::kDesc.cost(L.patch);
        CHECK_IN(before, 0.2, 1.3, "preset cost() units (the board gate is 1.3 u)");
        modal::kDesc.shed(L.patch, 1);
        const float r0 = modal::kDesc.cost(L.patch);
        modal::kDesc.shed(L.patch, 3);
        const float r1 = modal::kDesc.cost(L.patch);
        CHECK(r0 <= before && r1 <= r0);
        CHECK(allClean(enginehost::play(L, {{0, 127, 60}}, ms(300))));
    }
    enginehost::Lane full(modal::kDesc, presetValues(modal::kDesc, "TOM"));
    const float c = modal::kDesc.cost(full.patch);
    modal::kDesc.shed(full.patch, 3);
    CHECK(modal::kDesc.cost(full.patch) < c);
    const int16_t* v = presetValues(modal::kDesc, "TOM");
    enginehost::Lane a(modal::kDesc, v, 0), b(modal::kDesc, v, 1);
    const std::vector<float> x = enginehost::play(a, {{0, 127, 60}}, ms(60)), y = enginehost::play(b, {{0, 127, 60}}, ms(60));
    double d = 0;
    for (size_t i = 0; i < x.size(); ++i) d = std::fmax(d, std::fabs((double)x[i] - y[i]));
    CHECK(d > 1e-5);
    int16_t one[modal::kParams];
    std::memcpy(one, presetValues(modal::kDesc, "BELL"), sizeof one);
    one[modal::STRETCH] = 0;
    const std::vector<double> pk = peaksHz(enginehost::hitOnce(modal::kDesc, one, ms(500)), ms(500), 30, 20000, 2);
    CHECK(!pk.empty() && std::fabs(cents(pk[0], hzOf(one[modal::TUNE]))) < 50);
}

static void testIdList() {
    std::vector<IdRow> r;
    for (int i = 0; i < modal::kDesc.nParams; ++i) {
        std::string name = modal::kDesc.params[i].name;
        for (char& c : name) if (c == ' ') c = '_';
        r.push_back({"modal." + std::to_string(i), name});
    }
    const std::string e = checkIdList(here() + "/../core/ids/modal.ids", r);
    if (!e.empty()) std::printf("FAIL %s\n", e.c_str());
    CHECK(e.empty());
}

// NOISE TONE, with NOISE at half: each end moves the sound its own way by some 5 dB, heard against the other end
static void testNoiseTone() {
    const auto tilt = [](const char* preset, int tone, double split, double top) {   // dB: what is over `split` Hz against what is under it
        std::vector<int16_t> v(engines::presetValues(modal::kDesc, preset), engines::presetValues(modal::kDesc, preset) + modal::kDesc.nParams);
        v[modal::NOISE] = 500;
        v[modal::NOISE_TONE] = (int16_t)tone;
        const Spectrum s = spectrum(enginehost::hitOnce(modal::kDesc, v.data(), 8192), 8192);
        double low = 0, high = 0;
        for (size_t k = 1; k < s.mag.size() && (double)k * s.hzPerBin < top; ++k) ((double)k * s.hzPerBin < split ? low : high) += s.mag[k] * s.mag[k];
        return 10 * std::log10(high / low);
    };
    for (const auto& [name, split, top] : {std::tuple<const char*, double, double>{"TOM", 270, 1500}, {"BELL", 300, 2000}}) {
        const double rest = tilt(name, 0, split, top);
        CHECK_IN(tilt(name, -1000, split, top) - rest, -12, -2, "NOISE TONE down, the modes' tilt, dB");
        CHECK_IN(tilt(name, 1000, split, top) - rest, 0.5, 12, "NOISE TONE up, the modes' tilt, dB");
    }
    CHECK_IN(tilt("TOM", 1000, 2000, 20000) - tilt("TOM", 0, 2000, 20000), 10, 40, "and its hiss over the modes, dB");
    CHECK_IN(tilt("TOM", -1000, 2000, 20000) - tilt("TOM", 0, 2000, 20000), -20, 1, "which is not there going down, dB");
}

int main() {
    const char* u = std::getenv("DBOY_UPDATE_GOLDEN");
    const bool update = u && *u && *u != '0';
    testRegistry();
    testDescriptor();
    testIdList();
    std::printf("Modal presets (velocity 127, COLOUR neutral):\n");
    for (const Bound& b : kBounds) testPreset(b, update);
    testBend();
    testRiseEnds();
    testListens();
    testStrikeKnobs(modal::kDesc, {modal::HARDNESS, modal::NOISE, modal::BURST, modal::BOUNCE, modal::RISE, modal::SCATTER, modal::NOISE_TONE}, "WOOD");
    testNoiseTone();
    testRestrike();
    testShedAndLanes();
    std::printf("modal: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
