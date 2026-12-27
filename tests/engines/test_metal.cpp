// Host tests for the Metal engine (firmware/src/engines/Metal.cpp). The sound bounds are the demo deputy's, committed before the goldens
// (kBounds); the render goldens may only be pinned inside them.
//   tests/build/engines/metal_test                          check
//   DBOY_UPDATE_GOLDEN=1 tests/build/engines/metal_test     rewrite tests/engines/golden/metal_*.wav (a change that MEANS to change the sound:
//                                                           say why in the pull request)
#include <algorithm>
#include <cstdlib>

#include "../app/Loudness.h"
#include "../core/IdList.h"
#include "EngineHost.h"
#include "Measure.h"
#include "engines/EngineDsp.h"
#include "engines/Metal.h"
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

struct Bound {
    const char* name;
    double peakLo, peakHi;   // dBFS at velocity 127
    double centLo, centHi;   // Hz, power-weighted, first 100 ms
    double decayLo, decayHi; // ms to -60 dB
    double above5k;          // least share of the energy above 5 kHz (0: none)
};
static const Bound kBounds[] = {
    {"CLOSED HAT", -12, -1, 6000, 12000,  30,  120, 0.70},
    {"OPEN HAT",   -12, -1, 6000, 12000, 300,  900, 0.60},
    {"CYMBAL",     -12, -1, 4000, 10000, 800, 2500, 0.60},
    {"COWBELL",    -10, -1,  600,  3000, 150,  600, 0},
    {"BELL",       -12, -1, 1000,  5000, 600, 2500, 0},
};

static float tailOf(const int16_t* v) {
    alignas(16) unsigned char patch[cap::kPatchBytes];
    HitCtx ctx{kSr, nullptr, nullptr, nullptr};
    metal::kDesc.compile(v, ctx, patch);
    return metal::kDesc.tail(patch);
}
static std::string fileName(const char* preset) {
    std::string n = std::string("metal_") + preset;
    for (char& c : n) c = c == ' ' ? '_' : (char)std::tolower((unsigned char)c);
    return n;
}

static void testRegistry() {
    CHECK(engines::find(core::unit::Metal) == &metal::kDesc);
    CHECK(metal::kDesc.id == core::unit::Metal && metal::kDesc.id != core::unit::Drum);
    for (int i = 0; i < engines::count(); ++i)
        for (int j = i + 1; j < engines::count(); ++j) CHECK(engines::at(i)->id != engines::at(j)->id);
}

static void testDescriptor() {
    const EngineDesc& d = metal::kDesc;
    checkDescriptor(d);
    CHECK(d.nParams == metal::kParams);
    CHECK((d.flags & kOneObject) && (d.flags & kMono) && d.arenaBytes == 0);
    for (int i = 0; i < metal::kPresetCount; ++i)
        for (int k = 0; k < d.nParams; ++k) CHECK(d.params[k].lo <= metal::kPresets[i].v[k] && metal::kPresets[i].v[k] <= d.params[k].hi);
    CHECK_IN(metal::kDeclickMs, 1.0, 2.0, "declick ms");
    // OPEN HAT is CLOSED HAT with longer decays and nothing else (the bounds: open and closed by a decay locked per step)
    const int16_t* c = presetValues(metal::kDesc, "CLOSED HAT");
    const int16_t* o = presetValues(metal::kDesc, "OPEN HAT");
    for (int k = 0; k < metal::kParams; ++k)
        if (k != metal::LO_DECAY && k != metal::HI_DECAY) CHECK(c[k] == o[k]);
    CHECK(o[metal::LO_DECAY] > c[metal::LO_DECAY] && o[metal::HI_DECAY] > c[metal::HI_DECAY]);
}

// A SET from under its range (a value no knob could have set) plays the first Set, as one from over it always did: nothing is read from before the table.
static void testSetUnderRange() {
    int16_t v[metal::kParams];
    std::memcpy(v, presetValues(metal::kDesc, kBounds[0].name), sizeof v);
    alignas(16) unsigned char first[cap::kPatchBytes] = {}, under[cap::kPatchBytes] = {};
    const HitCtx ctx{kSr, nullptr, nullptr, nullptr};
    v[metal::SET] = 0;
    metal::kDesc.compile(v, ctx, first);
    for (const int set : {-1, -3, -48, -32768}) {
        v[metal::SET] = (int16_t)set;
        metal::kDesc.compile(v, ctx, under);
        CHECK(std::memcmp(first, under, metal::kDesc.patchBytes) == 0);
    }
}

static void testPreset(const Bound& b, bool update) {
    const int16_t* pr = presetValues(metal::kDesc, b.name);
    CHECK(pr != nullptr);
    if (!pr) return;
    const int16_t* v = pr;
    const std::vector<float> x = enginehost::hitOnce(metal::kDesc, v, ms(3000));
    const double tail = tailOf(v);
    int at = 0;
    const double peak = lineDb(peakOf(x, &at)), cent = centroid(x, ms(100)), dec = decay60(x);
    std::printf("  %-10s peak %6.2f dBFS at %5.2f ms  centroid %6.0f Hz  decay %5.0f ms (descriptor %5.0f)", b.name, peak, at * 1000.0 / kSr, cent, dec * 1000, tail * 1000);
    CHECK_IN(peak, b.peakLo, b.peakHi, "peak dBFS");
    CHECK_IN(cent, b.centLo, b.centHi, "centroid Hz");
    CHECK_IN(dec * 1000.0, b.decayLo, b.decayHi, "decay ms");
    CHECK_IN(dec, 0.9 * tail, 1.1 * tail, "decay against the descriptor");
    if (b.above5k > 0) {
        double below, above;
        energySplit(x, ms(500), 0, 5000, below, above);
        std::printf("  >5 kHz %4.1f%%", above * 100);
        CHECK_IN(above, b.above5k, 1.0, "energy share above 5 kHz");
    }
    if (std::strcmp(b.name, "COWBELL") == 0) {
        const std::vector<double> pk = peaksHz(x, ms(300), 100, 2000, 2);
        CHECK(pk.size() == 2);
        if (pk.size() == 2) {
            const double r = std::max(pk[0], pk[1]) / std::min(pk[0], pk[1]);
            std::printf("  peaks %.0f, %.0f Hz (ratio %.3f)", pk[0], pk[1], r);
            CHECK_IN(r, 1.4, 1.6, "cowbell's two strongest peaks, ratio");
        }
    }
    if (std::strcmp(b.name, "BELL") == 0) {
        const double tuned = 440.0 * std::pow(2.0, (v[metal::TUNE] * 0.1 - 69.0) / 12.0);
        const std::vector<double> pk = peaksHz(x, ms(500), 50, 20000, 1);
        CHECK(!pk.empty());
        if (!pk.empty()) {
            std::printf("  strongest %.0f Hz (tuned %.0f)", pk[0], tuned);
            CHECK_IN(std::fabs(cents(pk[0], tuned)), 0, 50, "bell's strongest peak, cents off the tuned pitch");
            enginehost::Lane up(metal::kDesc, v);
            const std::vector<double> p2 = peaksHz(enginehost::play(up, {{0, 127, 72}}, ms(500)), ms(500), 50, 20000, 1);
            CHECK(!p2.empty() && std::fabs(cents(p2[0], 2 * tuned)) <= 50);
        }
    }
    std::printf("\n");
    checkHit(metal::kDesc, v, x, dec, tail, metal::kDeclickMs);
    // METAL_DUMP=prefix: the raw float render of each preset, for comparing the host's with the WASM build's (tests/engines/CMakeLists.txt)
    if (const char* dump = std::getenv("METAL_DUMP")) {
        if (FILE* f = std::fopen((std::string(dump) + "_" + fileName(b.name) + ".f32").c_str(), "wb")) { std::fwrite(x.data(), sizeof(float), x.size(), f); std::fclose(f); }
    }
    checkGolden(fileName(b.name), x, tail, update);
}

// The listen points move what they name; nothing breaks at the ends of their ranges.
static void testListens() {
    // DECAY at -1 on the open hat lands inside the closed hat's window (30 to 120 ms); at +1 it rings longer
    const int16_t* o = presetValues(metal::kDesc, "OPEN HAT");
    enginehost::Lane shut(metal::kDesc, o);
    shut.mod.listen[0] = -1.0f;
    const double closed = decay60(enginehost::play(shut, {{0, 127, 60}}, ms(1500))) * 1000.0;
    CHECK_IN(closed, 30, 120, "OPEN HAT with DECAY -1, ms");
    enginehost::Lane longer(metal::kDesc, o);
    longer.mod.listen[0] = 0.5f;
    CHECK(decay60(enginehost::play(longer, {{0, 127, 60}}, ms(3000))) > 1.5 * decay60(enginehost::hitOnce(metal::kDesc, o, ms(3000))));
    // TONE moves the bands: +1 brightens, -1 darkens
    const int16_t* cy = presetValues(metal::kDesc, "CYMBAL");
    const double c0 = centroid(enginehost::hitOnce(metal::kDesc, cy, ms(200)), ms(100));
    enginehost::Lane dark(metal::kDesc, cy);
    dark.mod.listen[1] = -1.0f;
    CHECK(centroid(enginehost::play(dark, {{0, 127, 60}}, ms(200)), ms(100)) < 0.8 * c0);
    // SPREAD at its floor puts every oscillator on TUNE: the cowbell becomes one pitch
    const int16_t* cb = presetValues(metal::kDesc, "COWBELL");
    enginehost::Lane one(metal::kDesc, cb);
    one.mod.listen[2] = -1.0f;
    const std::vector<double> pk = peaksHz(enginehost::play(one, {{0, 127, 60}}, ms(300)), ms(300), 100, 2000, 1);
    CHECK(!pk.empty() && std::fabs(cents(pk[0], 440.0 * std::pow(2.0, (cb[metal::TUNE] * 0.1 - 69.0) / 12.0))) < 50);
    // a moving SPREAD and TONE (Smooth) and the ends of every point stay clean
    for (float e : {-1.0f, 1.0f})
        for (int p = 0; p < metal::kPresetCount; ++p) {
            enginehost::Lane L(metal::kDesc, metal::kPresets[p].v);
            for (float& l : L.mod.listen) l = e;
            CHECK(allClean(enginehost::play(L, {{0, 127, 60}}, ms(500))));
        }
    {
        enginehost::Lane L(metal::kDesc, cy);
        L.strike(127);
        std::vector<float> out((size_t)(ms(400) / enginehost::kSeg * enginehost::kSeg), 0.0f);
        for (int i = 0; i < (int)out.size(); i += enginehost::kSeg) {
            const float t = (float)i / (float)out.size();
            L.mod.listen[1] = 2.0f * t - 1.0f;
            L.mod.listen[2] = 1.0f - 2.0f * t;
            L.render(out.data() + i, enginehost::kSeg);
        }
        CHECK(allClean(out));
        CHECK_IN(maxJump(out, 1, (int)out.size()), 0, 1.0, "largest step under moving TONE and SPREAD");
    }
}

// A closed hit on an open hat's lane chokes it: the open tail is gone after the declick, and the cut is no larger than a clean re-strike.
// VEL BRIGHT: a soft hit is darker, a full one is what it was.
static void testVelBright() {
    int16_t v[metal::kParams];
    std::memcpy(v, presetValues(metal::kDesc, "CYMBAL"), sizeof v);
    const auto bright = [&](int vel) { enginehost::Lane L(metal::kDesc, v); return centroid(enginehost::play(L, {{0, (uint8_t)vel, 60}}, ms(200)), ms(100)); };
    const double hard = bright(127), soft = bright(40);
    CHECK(std::fabs(soft / hard - 1.0) < 0.01);   // at rest velocity is loudness alone
    v[metal::VEL_BRIGHT] = 1000;
    std::printf("  VEL BRIGHT: a soft hit's centroid %.0f to %.0f Hz\n", soft, bright(40));
    CHECK(std::fabs(bright(127) / hard - 1.0) < 0.001 && bright(40) < 0.8 * soft && bright(90) > bright(40));
    CHECK(allClean(enginehost::hitOnce(metal::kDesc, v, ms(200))));
}

static void testChoke() {
    const int16_t* o = presetValues(metal::kDesc, "OPEN HAT");
    const int16_t* c = presetValues(metal::kDesc, "CLOSED HAT");
    // the lane holds one patch: a step lock swaps decays, so play the open hit, then re-strike with the closed patch compiled in
    enginehost::Lane L(metal::kDesc, o);
    const int at = ms(150);
    std::vector<float> y((size_t)ms(1000), 0.0f);
    L.strike(127);
    L.render(y.data(), at);
    metal::kDesc.compile(c, L.ctx, L.patch);   // the closed hat's locks, as the host compiles them at the note
    L.strike(127);
    L.render(y.data() + at, (int)y.size() - at);
    const std::vector<float> open = enginehost::hitOnce(metal::kDesc, o, (int)y.size());
    double after = 0, openAfter = 0;
    for (size_t i = (size_t)(at + ms(200)); i < y.size(); ++i) { after = std::fmax(after, std::fabs(y[i])); openAfter = std::fmax(openAfter, std::fabs(open[i])); }
    CHECK(after < 1e-3 * openAfter + 1e-6);   // choked: 200 ms after the closed hit there is nothing of the open tail left
    CHECK(maxJump(y, at, at + ms(metal::kDeclickMs) + enginehost::kSeg) <= 1.5 * maxJump(open, 1, (int)open.size()));
    CHECK(allClean(y));
}

// The shed rung drops the high-pass: it lowers cost() and leaves a clean sound. Two lanes' noise differs.
static void testShedAndLanes() {
    enginehost::Lane h(metal::kDesc, presetValues(metal::kDesc, "CYMBAL"));
    const float before = metal::kDesc.cost(h.patch);
    CHECK_IN(before, 0.3, 1.2, "CYMBAL cost() units (the board gate is 1.2 u)");
    metal::kDesc.shed(h.patch, 1);
    CHECK(metal::kDesc.cost(h.patch) < before);
    CHECK(allClean(enginehost::play(h, {{0, 127, 60}}, ms(300))));
    for (int p = 0; p < metal::kPresetCount; ++p) {
        enginehost::Lane L(metal::kDesc, metal::kPresets[p].v);
        CHECK_IN(metal::kDesc.cost(L.patch), 0.3, 1.2, "preset cost() units");
    }
    const int16_t* v = presetValues(metal::kDesc, "CLOSED HAT");
    enginehost::Lane a(metal::kDesc, v, 0), b(metal::kDesc, v, 1);
    const std::vector<float> x = enginehost::play(a, {{0, 127, 60}}, ms(60)), y = enginehost::play(b, {{0, 127, 60}}, ms(60));
    double d = 0;
    for (size_t i = 0; i < x.size(); ++i) d = std::fmax(d, std::fabs((double)x[i] - y[i]));
    CHECK(d > 1e-3);
}

static void testIdList() {
    std::vector<IdRow> r;
    for (int i = 0; i < metal::kDesc.nParams; ++i) {
        std::string name = metal::kDesc.params[i].name;
        if (i == metal::HPF) { CHECK(name == "LOW CUT"); name = "HPF"; }   // the list keeps the name it was born with; the knob says what players call it (#1203)
        for (char& c : name) if (c == ' ') c = '_';
        r.push_back({"metal." + std::to_string(i), name});
    }
    const std::string e = checkIdList(here() + "/../core/ids/metal.ids", r);
    if (!e.empty()) std::printf("FAIL %s\n", e.c_str());
    CHECK(e.empty());
}

// O23: the squares' edges fall between samples, so what is over half the rate does not fold back: two octaves up the cowbell holds its two
// tones' harmonics and little else (naive edges left -17 dB of false tones).
static void testFalseTones() {
    const int16_t* p = presetValues(metal::kDesc, "COWBELL");
    CHECK(p != nullptr);
    if (!p) return;
    enginehost::Lane lane(metal::kDesc, p);
    lane.strike(127, 84);
    std::vector<float> x(8192, 0.0f);
    lane.render(x.data(), (int)x.size());
    x.erase(x.begin(), x.begin() + 512);   // (past the attack, and faded in and out: the decaying lines stay narrow)
    x.resize(4096);
    for (size_t i = 0; i < x.size(); ++i) x[i] *= 0.5f - 0.5f * std::cos(2.0f * (float)M_PI * (float)i / (float)x.size());
    const Spectrum s = spectrum(x, (int)x.size());
    const double f0 = 4.0 * engines::dsp::hzOfTune(p[metal::TUNE]), f1 = 1.4815 * f0;
    double tot = 0, off = 0;
    for (size_t i = 4; i < s.mag.size(); ++i) {
        const double f = (double)i * s.hzPerBin, e = s.mag[i] * s.mag[i];
        tot += e;
        const auto from = [&](double h) { return std::fabs(f - h * std::fmax(1.0, std::round(f / h))); };
        if (std::fmin(from(f0), from(f1)) > 80.0) off += e;
    }
    std::printf("COWBELL at C6: false tones %.1f dB\n", 10 * std::log10(off / tot));
    CHECK(off < 1e-3 * tot);
}

static const int16_t kBowl[] = {metal::kPlate, 880, 420, metal::kTriangle, 100, 0, 960, 1060, 300, 2600, 900, 1160, 0, 1800, 600, 0};   // Temple Bowl (content/engines)
static_assert(sizeof kBowl / sizeof kBowl[0] == metal::kParams, "a value per knob");

// W17: a bowl at C6 has nothing of its own under 2 kHz (its lowest tone is at 5.3, the ring's lowest at 2.5): what is there has folded back.
static void testHighBowl() {
    enginehost::Lane lane(metal::kDesc, kBowl);
    std::vector<float> x = enginehost::play(lane, {{0, 127, 84}}, 9216);
    x.erase(x.begin(), x.begin() + 1024);
    for (size_t i = 0; i < x.size(); ++i) x[i] *= 0.5f - 0.5f * std::cos(2.0f * (float)M_PI * (float)i / (float)x.size());
    const Spectrum s = spectrum(x, (int)x.size());
    double tot = 0, low = 0;
    for (size_t i = 1; i < s.mag.size(); ++i) {
        const double e = s.mag[i] * s.mag[i];
        tot += e;
        if ((double)i * s.hzPerBin < 2000.0) low += e;
    }
    std::printf("Temple Bowl at C6: false tones %.1f dB\n", 10 * std::log10(low / tot));
    CHECK(low < 1e-4 * tot);
}

// A melody keeps its loudness: the bands stand still while the oscillators move under them, so a bowl was 22 dB louder two octaves up.
static double heard(const std::vector<float>& x) { return loudness(x, x, (int)enginehost::kSr); }
static void testKeysLevel() {
    for (const int16_t* v : {presetValues(metal::kDesc, "BELL"), presetValues(metal::kDesc, "COWBELL"), presetValues(metal::kDesc, "CYMBAL"), kBowl}) {
        double lo = 1e9, hi = -1e9;
        for (int note = 48; note <= 72; note += 6) {
            enginehost::Lane lane(metal::kDesc, v);
            const double l = heard(enginehost::play(lane, {{0, 127, (int8_t)note}}, ms(1000)));
            lo = std::fmin(lo, l);
            hi = std::fmax(hi, l);
        }
        std::printf("C3 to C5: %.1f dB between its loudest and quietest note\n", hi - lo);
        CHECK(hi - lo < 3.0);
    }
}

int main() {
    const char* u = std::getenv("DBOY_UPDATE_GOLDEN");
    const bool update = u && *u && *u != '0';
    testRegistry();
    testDescriptor();
    testSetUnderRange();
    testIdList();
    std::printf("Metal presets (velocity 127, COLOUR neutral):\n");
    for (const Bound& b : kBounds) testPreset(b, update);
    testFalseTones();
    testHighBowl();
    testKeysLevel();
    testListens();
    testVelBright();
    testChoke();
    testShedAndLanes();
    std::printf("metal: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
