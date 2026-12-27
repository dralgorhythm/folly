// Host tests for the String engine (firmware/src/engines/String.cpp). The sound bounds are committed before the goldens
// (kBounds); the render goldens may only be pinned inside them.
//   tests/build/engines/string_test                          check
//   DBOY_UPDATE_GOLDEN=1 tests/build/engines/string_test     rewrite tests/engines/golden/string_*.wav (a change that MEANS to change the sound:
//                                                            say why in the pull request)
#include <algorithm>
#include <cstdlib>

#include "../app/Loudness.h"
#include "../core/IdList.h"
#include "EngineHost.h"
#include "Measure.h"
#include "StrikeKnobs.h"
#include "engines/Registry.h"
#include "engines/String.h"

using namespace engines;
namespace st = engines::string;

// The strongest spectral peaks (local maxima over +-3 bins) in [loHz, hiHz), strongest first, over the first n samples.
static std::vector<std::pair<double, double>> peaks(const std::vector<float>& x, int n, double loHz, double hiHz) {
    const Spectrum s = spectrum(x, n);
    std::vector<std::pair<double, double>> pk;   // (magnitude, Hz)
    for (size_t i = 3; i + 3 < s.mag.size(); ++i) {
        const double f = (double)i * s.hzPerBin;
        if (f < loHz || f >= hiHz) continue;
        bool top = true;
        for (size_t j = i - 3; j <= i + 3 && top; ++j) if (j != i && s.mag[j] >= s.mag[i]) top = false;
        if (top) pk.push_back({s.mag[i], f});
    }
    std::sort(pk.begin(), pk.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    return pk;
}
// The fundamental: the lowest peak within 20 dB of the strongest one.
static double fundamentalHz(const std::vector<float>& x, int n) {
    const auto pk = peaks(x, n, 20, 20000);
    if (pk.empty()) return 0;
    double f = 1e9;
    for (const auto& p : pk) if (p.first >= 0.1 * pk[0].first) f = std::fmin(f, p.second);
    return f;
}
// The spectrum's largest magnitude within 3% of hz.
static double magNear(const std::vector<float>& x, int n, double hz) {
    const Spectrum s = spectrum(x, n);
    double m = 0;
    for (size_t i = 1; i < s.mag.size(); ++i) {
        const double f = (double)i * s.hzPerBin;
        if (std::fabs(f - hz) <= 0.03 * hz) m = std::fmax(m, s.mag[i]);
    }
    return m;
}
// The frequency of the strongest spectral line within a semitone of nearHz over [t0, t1) seconds: a Hann window and a parabola through the
// log magnitudes of the top bin and its neighbours (a fraction of a bin, so a few cents even at 32 Hz over a second).
static double lineHz(const std::vector<float>& x, double t0, double t1, double nearHz) {
    const int a = ms(t0 * 1000), b = ms(t1 * 1000), n = b - a;
    size_t N = 1;
    while (N < (size_t)n * 4) N <<= 1;   // zero-padded 4x
    std::vector<std::complex<double>> f(N);
    for (int i = 0; i < n; ++i) f[(size_t)i] = x[(size_t)(a + i)] * (0.5 - 0.5 * std::cos(2 * M_PI * i / (n - 1)));
    fft(f);
    const double hz = kSr / (double)N;
    const size_t lo = (size_t)(nearHz * 0.944 / hz), hi = (size_t)(nearHz * 1.06 / hz) + 1;
    size_t k = lo;
    for (size_t i = lo; i <= hi; ++i) if (std::abs(f[i]) > std::abs(f[k])) k = i;
    const double l = std::log(std::abs(f[k - 1]) + 1e-30), c = std::log(std::abs(f[k]) + 1e-30), r = std::log(std::abs(f[k + 1]) + 1e-30);
    const double d = l - 2 * c + r;
    return ((double)k + (d < 0 ? 0.5 * (l - r) / d : 0.0)) * hz;
}
static double cents(double a, double b) { return 1200.0 * std::log2(a / b); }
static double hzOf(int16_t tune) { return 440.0 * std::pow(2.0, (tune * 0.1 - 69.0) / 12.0); }

struct Bound {
    const char* name;
    double peakLo, peakHi;     // dBFS at velocity 127
    double centLo, centHi;     // Hz, power-weighted, first 200 ms
    double decayLo, decayHi;   // ms to -60 dB
    double peakMs;             // the peak lands within this many ms of the hit
};
static const Bound kBounds[] = {
    {"PLUCK", -10, -1, 300, 2500, 1000, 2500, 3},
    {"BASS",  -10, -1,  80,  800,  700, 2000, 5},
    {"PIPE",  -10, -1, 250, 2000,  250,  700, 5},
    {"MUTE",  -12, -1, 200, 1500,  120,  380, 5},
};

static float tailOf(const int16_t* v) {
    enginehost::Lane L(st::kDesc, v);
    return st::kDesc.tail(L.patch);
}
static std::string fileName(const char* preset) {
    std::string n = std::string("string_") + preset;
    for (char& c : n) c = c == ' ' ? '_' : (char)std::tolower((unsigned char)c);
    return n;
}
static std::vector<float> hitWith(const int16_t* v, int n, std::initializer_list<std::pair<int, float>> listens, int8_t note = 60) {
    enginehost::Lane L(st::kDesc, v);
    for (const auto& p : listens) L.mod.listen[p.first] = p.second;
    return enginehost::play(L, {{0, 127, note}}, n);
}

static void testRegistry() {
    CHECK(engines::find(core::unit::String) == &st::kDesc);
    for (int i = 0; i < engines::count(); ++i)
        for (int j = i + 1; j < engines::count(); ++j) CHECK(engines::at(i)->id != engines::at(j)->id);
}

static void testDescriptor() {
    const EngineDesc& d = st::kDesc;
    checkDescriptor(d);
    CHECK(d.nParams == st::kParams);
    CHECK((d.flags & kOneObject) && (d.flags & kMono) && d.arenaBytes == st::kArenaBytes);
    for (const ListenPoint& p : d.listen) CHECK(!p.name || !(p.modes & kSmooth));   // design §4: a body's structure is per hit
    for (int i = 0; i < st::kPresetCount; ++i)
        for (int k = 0; k < d.nParams; ++k) CHECK(d.params[k].lo <= st::kPresets[i].v[k] && st::kPresets[i].v[k] <= d.params[k].hi);
}

static void testPreset(const Bound& b, bool update) {
    const int16_t* pr = presetValues(st::kDesc, b.name);
    CHECK(pr != nullptr);
    if (!pr) return;
    const int16_t* v = pr;
    const std::vector<float> x = enginehost::hitOnce(st::kDesc, v, ms(4000));
    const double tail = tailOf(v);
    int at = 0;
    const double peak = lineDb(peakOf(x, &at)), cent = centroid(x, ms(200)), dec = decay60(x);
    const double f0 = fundamentalHz(x, ms(500)), tuned = hzOf(v[st::TUNE]);
    std::printf("  %-6s peak %6.2f dBFS at %5.2f ms  centroid %6.0f Hz  fundamental %6.1f Hz (tuned %6.1f)  decay %5.0f ms (descriptor %5.0f)\n",
                b.name, peak, at * 1000.0 / kSr, cent, f0, tuned, dec * 1000, tail * 1000);
    CHECK_IN(peak, b.peakLo, b.peakHi, "peak dBFS");
    CHECK_IN(at * 1000.0 / kSr, 0, b.peakMs, "ms to the peak");
    CHECK_IN(cent, b.centLo, b.centHi, "centroid Hz");
    CHECK_IN(dec * 1000.0, b.decayLo, b.decayHi, "decay ms");
    CHECK_IN(dec, 0.9 * tail, 1.1 * tail, "decay against the descriptor");
    // every preset is tuned: its fundamental is the note, and note +12 moves it an octave
    CHECK_IN(cents(f0, tuned), -50, 50, "fundamental against TUNE, cents");
    const std::vector<float> up = hitWith(v, ms(500), {}, 72);
    CHECK_IN(cents(fundamentalHz(up, ms(500)), 2 * tuned), -50, 50, "note +12 against an octave up, cents");
    if (std::strcmp(b.name, "PIPE") == 0)   // a tube: the even harmonics are gone
        for (int k = 2; k <= 6; k += 2) {
            const double even = magNear(x, ms(500), k * tuned);
            const double odd = std::fmax(magNear(x, ms(500), (k - 1) * tuned), magNear(x, ms(500), (k + 1) * tuned));
            CHECK_IN(dbfs(even) - dbfs(odd), -200, -20, "PIPE: an even harmonic against its odd neighbours, dB");
        }
    checkHit(st::kDesc, v, x, dec, tail, 1.5f);
    // STRING_DUMP=prefix: the raw float render of each preset, for comparing the host's with the WASM build's
    if (const char* dump = std::getenv("STRING_DUMP")) {
        if (FILE* f = std::fopen((std::string(dump) + "_" + fileName(b.name) + ".f32").c_str(), "wb")) { std::fwrite(x.data(), sizeof(float), x.size(), f); std::fclose(f); }
    }
    checkGolden(fileName(b.name), x, tail, update);
}

// The fractional delay keeps every pitch in tune, low to high, and TUBE moves no pitch (the tube's half-length tap with its flipped sign
// rings at the string's period); at TUBE 1000 the even harmonics are gone.
static void testTuning() {
    int16_t v[st::kParams];
    std::memcpy(v, presetValues(st::kDesc, "PLUCK"), sizeof v);
    v[st::DAMP] = 1000;   // a dark string: its fundamental dominates, so zero crossings read it
    v[st::DECAY] = 3000;
    double worst = 0;
    for (int16_t tune : {240, 330, 450, 570, 690, 810, 930, 1050}) {
        v[st::TUNE] = tune;
        const std::vector<float> x = enginehost::hitOnce(st::kDesc, v, ms(1000));
        const double c = cents(lineHz(x, 0.1, 1.0, hzOf(tune)), hzOf(tune));
        worst = std::fmax(worst, std::fabs(c));
        CHECK_IN(c, -10, 10, "pitch against TUNE, cents");
    }
    std::printf("  tuning: worst %.2f cents over TUNE 240..1050\n", worst);
    std::memcpy(v, presetValues(st::kDesc, "PLUCK"), sizeof v);
    for (int16_t tube : {0, 250, 500, 750, 1000}) {
        v[st::TUBE] = tube;
        const std::vector<float> x = enginehost::hitOnce(st::kDesc, v, ms(500));
        CHECK_IN(cents(fundamentalHz(x, ms(500)), hzOf(v[st::TUNE])), -50, 50, "fundamental against TUNE across TUBE, cents");
        CHECK(allClean(x) && peakOf(x) < 1.0);
    }
    v[st::TUBE] = 1000;
    const std::vector<float> x = enginehost::hitOnce(st::kDesc, v, ms(500));
    const double f0 = hzOf(v[st::TUNE]);
    for (int k = 2; k <= 6; k += 2) {
        const double even = magNear(x, ms(500), k * f0), odd = std::fmax(magNear(x, ms(500), (k - 1) * f0), magNear(x, ms(500), (k + 1) * f0));
        CHECK_IN(dbfs(even) - dbfs(odd), -200, -20, "TUBE 1000: an even harmonic against its odd neighbours, dB");
    }
}

// Every listen point moves what it names, is sampled per hit (moving it mid-hit changes nothing), and is clean at the ends of its range.
static void testListens() {
    const int16_t* pl = presetValues(st::kDesc, "PLUCK");
    const double d0 = decay60(enginehost::hitOnce(st::kDesc, pl, ms(4000)));
    CHECK(decay60(hitWith(pl, ms(4000), {{0, -1.0f}})) < 0.35 * d0);       // DECAY -1: a quarter
    CHECK(decay60(hitWith(pl, ms(8000), {{0, 0.5f}})) > 1.5 * d0);         // DECAY +0.5: twice
    const int16_t* bass = presetValues(st::kDesc, "BASS");
    const double c0 = centroid(enginehost::hitOnce(st::kDesc, bass, ms(200)), ms(200));
    CHECK(centroid(hitWith(bass, ms(200), {{1, 1.0f}}), ms(200)) > 1.1 * c0);  // POSITION to the bridge: thinner
    CHECK(centroid(hitWith(bass, ms(200), {{2, 1.0f}}), ms(200)) > 1.1 * c0);  // HARDNESS up: brighter
    CHECK(centroid(hitWith(bass, ms(200), {{2, -1.0f}}), ms(200)) < 0.9 * c0); // HARDNESS down: darker
    const std::vector<float> up = hitWith(pl, ms(500), {{3, 1.0f}});
    CHECK_IN(cents(fundamentalHz(up, ms(500)), 2 * hzOf(pl[st::TUNE])), -50, 50, "TUNE +1 against an octave up, cents");
    // per hit: a listen that moves after the hit's first render leaves that hit as it was
    {
        enginehost::Lane L(st::kDesc, pl);
        L.strike(127);
        std::vector<float> y((size_t)ms(400), 0.0f);
        L.render(y.data(), enginehost::kSeg);
        for (float& p : L.mod.listen) p = 1.0f;
        L.render(y.data() + enginehost::kSeg, (int)y.size() - enginehost::kSeg);
        const std::vector<float> x = enginehost::hitOnce(st::kDesc, pl, (int)y.size());
        CHECK(std::memcmp(x.data(), y.data(), y.size() * sizeof(float)) == 0);
    }
    for (float e : {-1.0f, 1.0f})
        for (int p = 0; p < st::kPresetCount; ++p) {
            enginehost::Lane L(st::kDesc, st::kPresets[p].v);
            for (float& l : L.mod.listen) l = e;
            const std::vector<float> y = enginehost::play(L, {{0, 127, 60}, {ms(100), 127, 96}}, ms(600));
            CHECK(allClean(y));
            CHECK_IN(peakOf(y), 0, 1.0, "peak with every listen at an end");
        }
}

// A re-strike plucks the string that is still ringing (no cut), the level stays bounded under a fast roll, and a hit at a new pitch
// crossfades the loop without a click.
static void testRestrike() {
    const int step = (int)std::lround(60.0 / 140.0 / 4.0 * kSr);
    for (int p = 0; p < st::kPresetCount; ++p) {
        const int16_t* v = st::kPresets[p].v;
        const std::vector<float> one = enginehost::hitOnce(st::kDesc, v, ms(1000));
        std::vector<enginehost::Hit> hits;
        for (int k = 0; k < 16; ++k) hits.push_back({k * step, 127, 60});
        enginehost::Lane L(st::kDesc, v);
        const std::vector<float> roll = enginehost::play(L, hits, step * 17);
        CHECK(allClean(roll));
        CHECK_IN(peakOf(roll) / peakOf(one), 0.9, 2.0, "roll peak over a single hit's");
        CHECK_IN(lineDb(peakOf(roll)), -120, -0.3, "roll peak dBFS (no clipping in a roll)");
        CHECK(std::memcmp(roll.data(), one.data(), (size_t)step * sizeof(float)) == 0);   // up to the second hit, the single hit
        // a melody on one lane: every hit a new pitch, onto the ringing string
        const int8_t notes[] = {60, 67, 55, 72, 48, 64, 59, 84};
        std::vector<enginehost::Hit> mel;
        for (int k = 0; k < 8; ++k) mel.push_back({k * step, 127, notes[k]});
        enginehost::Lane M(st::kDesc, v);
        const std::vector<float> y = enginehost::play(M, mel, step * 9);
        CHECK(allClean(y));
        CHECK_IN(lineDb(peakOf(y)), -120, -0.3, "melody peak dBFS");
        double clean = 0;
        for (int k = 0; k < 8; ++k) clean = std::fmax(clean, maxJump(hitWith(v, ms(300), {}, notes[k]), 1, ms(300)));
        double worst = 0;
        for (int k = 1; k < 8; ++k) worst = std::fmax(worst, maxJump(y, k * step, k * step + ms(1.5) + enginehost::kSeg));
        CHECK_IN(worst / clean, 0, 1.5, "new-pitch re-strike jump / clean jump");
    }
}

// Shed rungs lower cost() and stay clean; the cost model sits under the gate; two lanes' noise differs; no arena, no sound.
static void testLetGo() {
    const auto let = [](int knob, bool ends) {
        int16_t v[st::kParams];
        std::memcpy(v, presetValues(st::kDesc, "PLUCK"), sizeof v);
        v[st::LET_GO] = (int16_t)knob;
        enginehost::Lane L(st::kDesc, v);
        std::vector<float> y((size_t)ms(3000), 0.0f);
        L.strike(127);
        L.render(y.data(), ms(200));
        if (ends) st::kDesc.release(L.voice);
        L.render(y.data() + ms(200), (int)y.size() - ms(200));
        return y;
    };
    const std::vector<float> rings = let(0, false);
    CHECK(rings == let(0, true));       // at 0 the note's end is nothing
    CHECK(rings == let(1000, false));   // and at any value while the note lasts
    double last = decay60(rings);
    for (const int k : {200, 500, 800, 1000}) {
        const double t = decay60(let(k, true));
        CHECK(t < 0.95 * last);
        last = t;
    }
    CHECK_IN(1000 * last, 200, 260, "LET GO 1000 with the note over at 200 ms: still by, ms");
}

static void testBox() {
    int16_t v[st::kParams];
    for (int p = 0; p < st::kPresetCount; ++p) {
        std::memcpy(v, st::kPresets[p].v, sizeof v);
        v[st::BOX] = 900;
        const std::vector<float> bare = enginehost::hitOnce(st::kDesc, st::kPresets[p].v, ms(500));
        CHECK(bare == enginehost::hitOnce(st::kDesc, v, ms(500)));   // WOOD 0: no box, whatever its size
        v[st::WOOD] = 1000;
        const std::vector<float> y = enginehost::hitOnce(st::kDesc, v, ms(500));
        CHECK(allClean(y) && y != bare);
        CHECK_IN(20 * std::log10(peakOf(y) / peakOf(bare)), -5, 1.5, "in the box against bare, dB");
        CHECK(centroid(y, ms(200)) < centroid(bare, ms(200)));       // the wood takes the top
    }
}

static void testShedAndLanes() {
    for (int p = 0; p < st::kPresetCount; ++p) {
        int16_t v[st::kParams];
        std::memcpy(v, st::kPresets[p].v, sizeof v);
        v[st::TUBE] = 400;   // both taps sounding: the dearest loop
        enginehost::Lane L(st::kDesc, v);
        const float before = st::kDesc.cost(L.patch);
        CHECK_IN(before, 0.2, 2.2, "preset cost() units (the board gate is 2.2 u)");
        st::kDesc.shed(L.patch, 1);
        const float r0 = st::kDesc.cost(L.patch);
        CHECK(allClean(enginehost::play(L, {{0, 127, 60}}, ms(300))));
        st::kDesc.shed(L.patch, 3);
        const float r1 = st::kDesc.cost(L.patch);
        CHECK(r0 < before && r1 < r0);
        const std::vector<float> y = enginehost::play(L, {{0, 127, 60}}, ms(300));
        CHECK(allClean(y) && peakOf(y) < 1.0);
    }
    // a rung taken while a note rings (the governor does not wait for a rest) leaves that note as it was: no loop reads weights made for the other read
    for (int p = 0; p < st::kPresetCount; ++p)
        for (int note = 48; note < 72; ++note) {
            int16_t v[st::kParams];
            std::memcpy(v, st::kPresets[p].v, sizeof v);
            v[st::DECAY] = 8000;
            enginehost::Lane whole(st::kDesc, v), shed(st::kDesc, v);
            std::vector<float> a(ms(600), 0.0f), b(a);
            for (enginehost::Lane* L : {&whole, &shed}) {
                float* y = L == &whole ? a.data() : b.data();
                L->strike(127, (int8_t)note);
                L->render(y, ms(50));
                if (L == &shed) st::kDesc.shed(L->patch, 3);
                L->render(y + ms(50), ms(550));
            }
            CHECK(a == b);
        }
    const int16_t* v = presetValues(st::kDesc, "PIPE");
    enginehost::Lane a(st::kDesc, v, 0), b(st::kDesc, v, 1);
    const std::vector<float> x = enginehost::play(a, {{0, 127, 60}}, ms(60)), y = enginehost::play(b, {{0, 127, 60}}, ms(60));
    double d = 0;
    for (size_t i = 0; i < x.size(); ++i) d = std::fmax(d, std::fabs((double)x[i] - y[i]));
    CHECK(d > 1e-5);
    // a host that hands the lane no arena gets silence, not a crash
    enginehost::Lane none(st::kDesc, v);
    none.ctx.arena = nullptr;
    st::kDesc.compile(v, none.ctx, none.patch);
    const std::vector<float> z = enginehost::play(none, {{0, 127, 60}}, ms(20));
    CHECK(peakOf(z) == 0.0);
    CHECK(none.render(nullptr, 0) == 0);
}

static void testIdList() {
    std::vector<IdRow> r;
    for (int i = 0; i < st::kDesc.nParams; ++i) {
        std::string name = st::kDesc.params[i].name;
        for (char& c : name) if (c == ' ') c = '_';
        r.push_back({"string." + std::to_string(i), name});
    }
    const std::string e = checkIdList(here() + "/../core/ids/string.ids", r);
    if (!e.empty()) std::printf("FAIL %s\n", e.c_str());
    CHECK(e.empty());
}

// A melody keeps its loudness: C4 to C5 plays as loud as C3 to C4 (it was 2.5 dB louder, and 5 from C3 to C5). Means of four notes: a tube blown by
// noise lands a few dB either way on any one of them.
static double heard(const int16_t* v, int from) {
    double sum = 0;
    for (int note = from; note < from + 12; note += 3) {
        const std::vector<float> x = hitWith(v, ms(1000), {}, (int8_t)note);
        sum += loudness(x, x, (int)enginehost::kSr) / 4;
    }
    return sum;
}
static void testKeysLevel() {
    for (int p = 0; p < st::kPresetCount; ++p) {
        const double up = heard(st::kPresets[p].v, 60) - heard(st::kPresets[p].v, 48);
        std::printf("%-8s C4 to C5 is %+.1f dB from C3 to C4\n", st::kPresets[p].name, up);
        CHECK(std::fabs(up) < 1.5);
    }
}

int main() {
    const char* u = std::getenv("DBOY_UPDATE_GOLDEN");
    const bool update = u && *u && *u != '0';
    testRegistry();
    testDescriptor();
    testIdList();
    std::printf("String presets (velocity 127, COLOUR neutral):\n");
    for (const Bound& b : kBounds) testPreset(b, update);
    testTuning();
    testKeysLevel();
    testListens();
    testStrikeKnobs(st::kDesc, {st::HARDNESS, st::NOISE, st::BURST, st::BOUNCE, st::RISE, st::SCATTER, st::NOISE_TONE}, "MUTE");
    testLetGo();
    testBox();
    testRestrike();
    testShedAndLanes();
    std::printf("string: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
