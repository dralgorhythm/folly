// Host tests for the FM engine (firmware/src/engines/Fm.cpp). The sound bounds are kBounds: BELL is
// test_metal.cpp's Bell row. The goldens may only be pinned inside them.
//   tests/build/engines/fm_test                          check
//   DBOY_UPDATE_GOLDEN=1 tests/build/engines/fm_test     rewrite tests/engines/golden/fm_*.wav (a change that MEANS to change the sound: say
//                                                        why in the pull request)
#include <algorithm>
#include <cstdlib>

#include "../core/IdList.h"
#include "EngineHost.h"
#include "Measure.h"
#include "engines/Fm.h"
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
static double tunedHz(const int16_t* v) { return 440.0 * std::pow(2.0, (v[fm::TUNE] * 0.1 - 69.0) / 12.0); }

struct Bound {
    const char* name;
    double peakLo, peakHi;   // dBFS at velocity 127
    double centLo, centHi;   // Hz, power-weighted, first 100 ms
    double decayLo, decayHi; // ms to -60 dB
    bool rootStrongest;      // the strongest peak sits within 50 cents of the tuned pitch, and note +12 moves it an octave
};
static const Bound kBounds[] = {
    {"BELL",  -12, -1, 1000, 5000, 600, 2500, true},
    {"BASS",  -10, -1,   60,  600, 200, 1200, true},
    {"PLUCK", -12, -1,  500, 4000, 150,  800, false},
    {"CHORD", -12, -1,  250, 2500, 400, 1500, false},
};

static float tailOf(const int16_t* v) {
    alignas(16) unsigned char patch[cap::kPatchBytes];
    HitCtx ctx{kSr, nullptr, nullptr, nullptr};
    fm::kDesc.compile(v, ctx, patch);
    return fm::kDesc.tail(patch);
}
static std::string fileName(const char* preset) {
    std::string n = std::string("fm_") + preset;
    for (char& c : n) c = c == ' ' ? '_' : (char)std::tolower((unsigned char)c);
    return n;
}
static void strikeEv(enginehost::Lane& L, uint8_t vel, int8_t note, uint16_t gate, int8_t detune = 0) {
    NoteEvent ev{};
    ev.lane = L.lane; ev.step = core::kNoStep; ev.note = note; ev.vel = vel; ev.ratchet = 1; ev.gate = gate; ev.detune = detune;
    L.d.start(L.voice, L.patch, ev, L.ctx);
}

static void testRegistry() {
    CHECK(engines::find(core::unit::Fm) == &fm::kDesc);
    CHECK(fm::kDesc.id == core::unit::Fm);
    for (int i = 0; i < engines::count(); ++i)
        for (int j = i + 1; j < engines::count(); ++j) CHECK(engines::at(i)->id != engines::at(j)->id);
}

static void testDescriptor() {
    const EngineDesc& d = fm::kDesc;
    checkDescriptor(d);
    CHECK(d.nParams == fm::kParams);
    CHECK((d.flags & kChords) && (d.flags & kMono) && !(d.flags & kOneObject) && d.arenaBytes == 0);
    for (int i = 0; i < fm::kPresetCount; ++i)
        for (int k = 0; k < d.nParams; ++k) CHECK(d.params[k].lo <= fm::kPresets[i].v[k] && fm::kPresets[i].v[k] <= d.params[k].hi);
    CHECK_IN(fm::kDeclickMs, 1.0, 2.0, "declick ms");
    for (int c = 0; c < fm::kChordTypes; ++c) { int n = 0; fm::chordNotes(c, &n); CHECK(n >= 1 && n <= fm::kMaxNotes); }
}

static void testPreset(const Bound& b, bool update) {
    const int16_t* pr = presetValues(fm::kDesc, b.name);
    CHECK(pr != nullptr);
    if (!pr) return;
    const int16_t* v = pr;
    const std::vector<float> x = enginehost::hitOnce(fm::kDesc, v, ms(3000));
    const double tail = tailOf(v);
    int at = 0;
    const double peak = lineDb(peakOf(x, &at)), cent = centroid(x, ms(100)), dec = decay60(x);
    std::printf("  %-6s peak %6.2f dBFS at %5.2f ms  centroid %6.0f Hz  decay %5.0f ms (descriptor %5.0f)", b.name, peak, at * 1000.0 / kSr, cent, dec * 1000, tail * 1000);
    CHECK_IN(peak, b.peakLo, b.peakHi, "peak dBFS");
    CHECK_IN(cent, b.centLo, b.centHi, "centroid Hz");
    CHECK_IN(dec * 1000.0, b.decayLo, b.decayHi, "decay ms");
    CHECK_IN(dec, 0.9 * tail, 1.1 * tail, "decay against the descriptor");
    const double tuned = tunedHz(v);
    if (b.rootStrongest) {
        const std::vector<double> pk = peaksHz(x, ms(500), 30, 20000, 1);
        CHECK(!pk.empty());
        if (!pk.empty()) {
            std::printf("  strongest %.0f Hz (tuned %.0f)", pk[0], tuned);
            CHECK_IN(std::fabs(cents(pk[0], tuned)), 0, 50, "strongest peak, cents off the tuned pitch");
            enginehost::Lane up(fm::kDesc, v);
            const std::vector<double> p2 = peaksHz(enginehost::play(up, {{0, 127, 72}}, ms(500)), ms(500), 30, 20000, 1);
            CHECK(!p2.empty() && std::fabs(cents(p2[0], 2 * tuned)) <= 50);
        }
    }
    if (v[fm::CHORD] != fm::kOff) {   // the one-voice chord: every chord tone is one of the strongest peaks
        int n = 0;
        const int8_t* semis = fm::chordNotes(v[fm::CHORD], &n);
        const std::vector<double> pk = peaksHz(x, ms(500), 30, 20000, n + 2);
        std::printf("  tones");
        for (int k = 0; k < n; ++k) {
            const double want = tuned * std::pow(2.0, semis[k] / 12.0);
            bool found = false;
            for (double f : pk) found = found || std::fabs(cents(f, want)) <= 50;
            std::printf(" %.0f%s", want, found ? "" : "(missing)");
            CHECK(found);
        }
    }
    std::printf("\n");
    checkHit(fm::kDesc, v, x, dec, tail, fm::kDeclickMs);
    // FM_DUMP=prefix: the raw float render of each preset, for comparing the host's with the WASM build's
    if (const char* dump = std::getenv("FM_DUMP")) {
        if (FILE* f = std::fopen((std::string(dump) + "_" + fileName(b.name) + ".f32").c_str(), "wb")) { std::fwrite(x.data(), sizeof(float), x.size(), f); std::fclose(f); }
    }
    checkGolden(fileName(b.name), x, tail, update);
}

// No oversampling: the index is held under the band. A high note with the index at full scale stays one clean partial (no fold-back).
static void testBandLimit() {
    int16_t v[fm::kParams];
    std::memcpy(v, presetValues(fm::kDesc, "BELL"), sizeof v);
    v[fm::INDEX] = 1000; v[fm::IDX_DECAY] = 8000; v[fm::FEEDBACK] = 1000; v[fm::TUNE] = 1200;   // MIDI 120, 8.4 kHz
    v[fm::RATIO] = 4;                                                                         // modulator 16.7 kHz
    const std::vector<float> x = enginehost::hitOnce(fm::kDesc, v, ms(300));
    CHECK(allClean(x));
    const Spectrum s = spectrum(x, ms(250));
    const double fc = tunedHz(v);
    double tot = 0, near = 0;
    for (size_t i = 1; i < s.mag.size(); ++i) {
        const double p = s.mag[i] * s.mag[i], f = (double)i * s.hzPerBin;
        tot += p; if (std::fabs(cents(f, fc)) < 100) near += p;
    }
    CHECK_IN(near / tot, 0.99, 1.0, "share of a high note's energy at its carrier (band limit)");
    // a low note keeps its index: the same patch two octaves down is rich
    v[fm::TUNE] = 600; v[fm::RATIO] = 1;
    const std::vector<float> lo = enginehost::hitOnce(fm::kDesc, v, ms(300));
    CHECK(centroid(lo, ms(100)) > 3.0 * tunedHz(v));
}

// The listen points move what they name; nothing breaks at the ends of their ranges or while they move.
static void testListens() {
    const int16_t* b = presetValues(fm::kDesc, "BELL");
    const double c0 = centroid(enginehost::hitOnce(fm::kDesc, b, ms(200)), ms(100));
    enginehost::Lane hot(fm::kDesc, b);   // INDEX up: brighter
    hot.mod.listen[0] = 0.5f;
    CHECK(centroid(enginehost::play(hot, {{0, 127, 60}}, ms(200)), ms(100)) > 1.2 * c0);
    enginehost::Lane none(fm::kDesc, b);  // INDEX to the floor: the carrier alone
    none.mod.listen[0] = -1.0f;
    const std::vector<double> pk = peaksHz(enginehost::play(none, {{0, 127, 60}}, ms(300)), ms(300), 30, 20000, 2);
    CHECK(!pk.empty() && std::fabs(cents(pk[0], tunedHz(b))) < 50);
    enginehost::Lane ratio(fm::kDesc, b); // RATIO, per hit: a different spectrum, the same pitch
    ratio.mod.listen[1] = 0.5f;
    const std::vector<float> rx = enginehost::play(ratio, {{0, 127, 60}}, ms(200)), bx = enginehost::hitOnce(fm::kDesc, b, ms(200));
    CHECK(maxJump(rx, 1, (int)rx.size()) > 0 && std::fabs(centroid(rx, ms(100)) - centroid(bx, ms(100))) > 50);
    enginehost::Lane shortD(fm::kDesc, b);   // DECAY -1: an eighth of the time
    shortD.mod.listen[3] = -1.0f;
    CHECK(decay60(enginehost::play(shortD, {{0, 127, 60}}, ms(3000))) < 0.25 * decay60(enginehost::hitOnce(fm::kDesc, b, ms(3000))));
    for (float e : {-1.0f, 1.0f})
        for (int p = 0; p < fm::kPresetCount; ++p) {
            enginehost::Lane L(fm::kDesc, fm::kPresets[p].v);
            for (float& l : L.mod.listen) l = e;
            CHECK(allClean(enginehost::play(L, {{0, 127, 60}}, ms(500))));
        }
    {   // INDEX and FEEDBACK moving (Smooth) stay clean and step-free
        enginehost::Lane L(fm::kDesc, presetValues(fm::kDesc, "BASS"));
        L.strike(127);
        std::vector<float> out((size_t)(ms(400) / enginehost::kSeg * enginehost::kSeg), 0.0f);
        for (int i = 0; i < (int)out.size(); i += enginehost::kSeg) {
            const float t = (float)i / (float)out.size();
            L.mod.listen[0] = 2.0f * t - 1.0f;
            L.mod.listen[2] = 1.0f - 2.0f * t;
            L.render(out.data() + i, enginehost::kSeg);
        }
        CHECK(allClean(out));
        CHECK_IN(maxJump(out, 1, (int)out.size()), 0, 0.5, "largest step under moving INDEX and FEEDBACK");
    }
}

// SUSTAIN above 0 holds a gated note until release(), which then falls over RELEASE; gate 0 (the engine decides) rings as a one-shot.
// detune (design L22) moves the pitch by its cents.
static void testGateAndDetune() {
    int16_t v[fm::kParams];
    std::memcpy(v, presetValues(fm::kDesc, "PLUCK"), sizeof v);
    v[fm::SUSTAIN] = 500; v[fm::RELEASE] = 200;
    enginehost::Lane L(fm::kDesc, v);
    strikeEv(L, 127, 60, 96);
    std::vector<float> held((size_t)ms(1500), 0.0f);
    L.render(held.data(), (int)held.size());
    double late = 0;
    for (size_t i = held.size() - (size_t)ms(100); i < held.size(); ++i) late = std::fmax(late, std::fabs(held[i]));
    CHECK_IN(dbfs(late) - dbfs(peakOf(held)), -12, 0, "held note at 1.5 s against its peak, dB (SUSTAIN 500)");
    fm::kDesc.release(L.voice);
    std::vector<float> rel((size_t)ms(600), 0.0f);
    int idleAt = -1;
    for (int i = 0; i < (int)rel.size(); i += enginehost::kSeg)
        if (!L.render(rel.data() + i, enginehost::kSeg)) { idleAt = i; break; }
    CHECK(idleAt > 0);
    CHECK_IN(idleAt * 1000.0 / kSr, 150, 350, "release to idle, ms (RELEASE 200)");
    CHECK(allClean(rel));
    enginehost::Lane one(fm::kDesc, v);   // gate 0: a one-shot, idle after its decay even with SUSTAIN set
    strikeEv(one, 127, 60, 0);
    std::vector<float> os((size_t)ms(1500), 0.0f);
    CHECK(one.render(os.data(), (int)os.size()) == 0);
    const int16_t* b = presetValues(fm::kDesc, "BELL");
    enginehost::Lane up(fm::kDesc, b), down(fm::kDesc, b);
    strikeEv(up, 127, 60, 0, 50);
    std::vector<float> ux((size_t)ms(500), 0.0f);
    up.render(ux.data(), (int)ux.size());
    const std::vector<double> pk = peaksHz(ux, ms(500), 30, 20000, 1);
    CHECK(!pk.empty() && std::fabs(cents(pk[0], tunedHz(b)) - 50) < 15);
}

// The one-voice chord costs one voice of the pool. Shed rung 0 (carriers on the root's modulator) brings a chord's cost() under the design's
// 1.3 u with every note still sounding at its pitch; a single note has nothing to shed.
static void testCostAndShed() {
    for (int p = 0; p < fm::kPresetCount; ++p) {
        enginehost::Lane L(fm::kDesc, fm::kPresets[p].v);
        const bool chord = fm::kPresets[p].v[fm::CHORD] != fm::kOff;   // design ceiling 1.3 u a voice; a 4-note chord in one voice under 2
        CHECK_IN(fm::kDesc.cost(L.patch), 0.3, chord ? 2.0 : 1.3, "preset cost() units");
    }
    const int16_t* c = presetValues(fm::kDesc, "CHORD");
    enginehost::Lane k(fm::kDesc, c);
    const float before = fm::kDesc.cost(k.patch);
    fm::kDesc.shed(k.patch, 1);
    CHECK_IN(fm::kDesc.cost(k.patch), 0.3, std::fmin(0.7 * before, 1.3), "a chord's cost() after shed rung 0");
    const std::vector<float> x = enginehost::play(k, {{0, 127, 60}}, ms(500));
    CHECK(allClean(x));
    int n = 0;
    const int8_t* semis = fm::chordNotes(c[fm::CHORD], &n);
    const std::vector<double> pk = peaksHz(x, ms(500), 30, 20000, n + 3);
    for (int i = 0; i < n; ++i) {
        bool found = false;
        for (double f : pk) found = found || std::fabs(cents(f, tunedHz(c) * std::pow(2.0, semis[i] / 12.0))) <= 50;
        CHECK(found);
    }
    enginehost::Lane one(fm::kDesc, presetValues(fm::kDesc, "BELL"));
    const float single = fm::kDesc.cost(one.patch);
    fm::kDesc.shed(one.patch, 1);
    CHECK(fm::kDesc.cost(one.patch) == single);
}

// IDX HOLD, KEY IDX, BEND and BEND TIME: each does what it says, and at rest none is there.
static void testNewKnobs() {
    int16_t v[fm::kParams];
    std::memcpy(v, presetValues(fm::kDesc, "BASS"), sizeof v);
    v[fm::RATIO] = 1; v[fm::FEEDBACK] = 0; v[fm::INDEX] = 500; v[fm::IDX_DECAY] = 100; v[fm::TUNE] = 600; v[fm::DECAY] = 3000; v[fm::VEL_IDX] = 0;
    const auto play = [&](int note, int n) { enginehost::Lane L(fm::kDesc, v); return enginehost::play(L, {{0, 127, (int8_t)note}}, n); };
    const auto bright = [&](int note, int at) { const std::vector<float> x = play(note, at + ms(100)); return centroid(std::vector<float>(x.begin() + at, x.end()), ms(100)); };
    // the hold keeps the index, and the hit's own brightness stays where INDEX has it
    const double hit0 = bright(60, 0), late0 = bright(60, ms(400));
    v[fm::IDX_HOLD] = 500; const double half = bright(60, ms(400));
    v[fm::IDX_HOLD] = 1000; const double hit1 = bright(60, 0), late1 = bright(60, ms(400));
    std::printf("  IDX HOLD: centroid after 400 ms %.0f, %.0f, %.0f Hz; the hit's %.0f, %.0f\n", late0, half, late1, hit0, hit1);
    CHECK(half > 1.1 * late0 && late1 > 1.2 * half);
    CHECK(std::fabs(late1 / hit1 - 1.0) < 0.1);
    // KEY IDX: an octave up is plainer against its own pitch, middle C and under are as they were
    const double c4 = bright(60, 0), c5 = bright(72, 0), c3 = bright(48, 0);
    v[fm::KEY_IDX] = 1000;
    std::printf("  KEY IDX: an octave up %.0f to %.0f Hz\n", c5, bright(72, 0));
    CHECK(bright(60, 0) == c4 && bright(48, 0) == c3 && bright(72, 0) < 0.85 * c5);
    v[fm::KEY_IDX] = 0; v[fm::IDX_HOLD] = 0; v[fm::INDEX] = 0;
    // BEND starts the note off its pitch, and it comes home over BEND TIME
    const double home = tunedHz(v);
    v[fm::BEND] = 120; v[fm::BEND_TIME] = 1000;
    const std::vector<float> down = play(60, ms(1500));
    const double first = pitchHz(down, 0.0, 0.03), last = pitchHz(down, 1.2, 1.4);
    std::printf("  BEND +12 st: %.0f Hz at first, %.0f at last (home %.0f)\n", first, last, home);
    CHECK_IN(cents(first, home), 900, 1200, "cents over home in the first 30 ms");
    CHECK_IN(std::fabs(cents(last, home)), 0, 5, "cents off home once it has arrived");
    v[fm::BEND_TIME] = 100;
    CHECK_IN(std::fabs(cents(pitchHz(play(60, ms(400)), 0.15, 0.35), home)), 0, 5, "cents off home, a short BEND TIME");
    v[fm::BEND] = -120; v[fm::BEND_TIME] = 1000;
    CHECK_IN(cents(pitchHz(play(60, ms(100)), 0.0, 0.05), home), -1200, -800, "cents under home");
    // however the host cuts the block, and with all of them on a chord at the top of the keys
    v[fm::INDEX] = 1000; v[fm::IDX_HOLD] = 1000; v[fm::CHORD] = fm::kStack; v[fm::BEND] = 480; v[fm::TUNE] = 1350;
    for (const int note : {24, 60, 108}) CHECK(allClean(play(note, ms(500))));
    // moved while it sounds: IDX HOLD swept both ways makes no step
    v[fm::CHORD] = fm::kOff; v[fm::BEND] = 0; v[fm::TUNE] = 480; v[fm::INDEX] = 500; v[fm::IDX_HOLD] = 500;
    enginehost::Lane L(fm::kDesc, v);
    L.strike(127);
    std::vector<float> out((size_t)(ms(600) / enginehost::kSeg * enginehost::kSeg), 0.0f);
    for (int i = 0; i < (int)out.size(); i += enginehost::kSeg) {
        L.mod.listen[4] = std::sin((float)i / (float)out.size() * 12.0f);
        L.render(out.data() + i, enginehost::kSeg);
    }
    CHECK(allClean(out) && peakOf(out) < 1.0);
    CHECK_IN(maxJump(out, 1, (int)out.size()), 0, 0.5, "largest step under a moving IDX HOLD");
}

static void testIdList() {
    std::vector<IdRow> r;
    for (int i = 0; i < fm::kDesc.nParams; ++i) {
        std::string name = fm::kDesc.params[i].name;
        for (char& ch : name) if (ch == ' ') ch = '_';
        r.push_back({"fm." + std::to_string(i), name});
    }
    const std::string e = checkIdList(here() + "/../core/ids/fm.ids", r);
    if (!e.empty()) std::printf("FAIL %s\n", e.c_str());
    CHECK(e.empty());
}

int main() {
    const char* u = std::getenv("DBOY_UPDATE_GOLDEN");
    const bool update = u && *u && *u != '0';
    testRegistry();
    testDescriptor();
    testIdList();
    std::printf("FM presets (velocity 127, COLOUR neutral):\n");
    for (const Bound& b : kBounds) testPreset(b, update);
    testBandLimit();
    testListens();
    testNewKnobs();
    testGateAndDetune();
    testCostAndShed();
    std::printf("fm: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
