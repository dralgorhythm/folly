// Host tests for the Grain engine (firmware/src/engines/Grain.cpp). The sound bounds are kBounds. The goldens may only be pinned inside them.
//   tests/build/engines_test_grain                          check
//   DBOY_UPDATE_GOLDEN=1 tests/build/engines_test_grain     rewrite tests/engines/golden/grain_*.wav (a change that MEANS to change the
//                                                           sound: add a line to the change manifest)
// The presets play the built-in samples, as the device does with no card. The rest plays samples made here, whose pitch and place are known.
#include <algorithm>
#include <cstdlib>
#include <memory>

#include "../core/IdList.h"
#include "EngineHost.h"
#include "Measure.h"
#include "app/Roles.h"
#include "engines/EngineDsp.h"
#include "engines/Grain.h"
#include "engines/Registry.h"

using namespace engines;
using grain::kDesc;

struct Bound {
    const char* name;
    double peakLo, peakHi;   // dBFS at velocity 127
    double centLo, centHi;   // Hz, power-weighted, first 200 ms
    double decayLo, decayHi; // ms to -60 dB
};
static const Bound kBounds[] = {
    {"FROST",   -24, -1, 3000, 14000, 1800, 3000},
    {"HAZE",    -20, -1,  100,  1500, 1300, 2300},
    {"STUTTER", -14, -1,  200,  1000,  200,  400},
    {"GRAVEL",  -24, -1, 1500, 10000,  450,  900},
};
constexpr double kMaxCost = 4.0;   // u a voice at the densest cloud, every grain an octave up (design section 2 had 2.9, before those were low-passed)

static double cents(double a, double b) { return 1200.0 * std::log2(a / b); }
// The strongest spectral peak's frequency over samples [a, a + n), between bins by a parabola.
static double strongestHz(const std::vector<float>& x, int a, int n) {
    const std::vector<float> y(x.begin() + a, x.begin() + a + n);
    const Spectrum s = spectrum(y, n);
    size_t k = 1;
    for (size_t i = 1; i + 1 < s.mag.size(); ++i) if (s.mag[i] > s.mag[k]) k = i;
    const double l = std::log(s.mag[k - 1] + 1e-12), c = std::log(s.mag[k] + 1e-12), r = std::log(s.mag[k + 1] + 1e-12);
    return ((double)k + 0.5 * (l - r) / (l - 2 * c + r)) * s.hzPerBin;
}
static std::string fileName(const char* preset) {
    std::string n = std::string("grain_") + preset;
    for (char& c : n) c = c == ' ' ? '_' : (char)std::tolower((unsigned char)c);
    return n;
}

// ---- samples made here
struct TestLib {
    std::unique_ptr<app::SampleLib> lib{new app::SampleLib};
    std::vector<std::vector<int16_t>> audio;
    template <class F> int add(int frames, uint32_t rate, F f) {   // f(seconds) in -1..1
        audio.emplace_back((size_t)frames);
        for (int i = 0; i < frames; ++i) audio.back()[(size_t)i] = (int16_t)std::lround(32767.0 * f(i / (double)rate));
        app::SampleItem& it = lib->items[lib->count];
        std::memset(&it, 0, sizeof it);
        it.length = (uint32_t)frames; it.rate = rate; it.data = audio.back().data();
        return lib->count++;
    }
};
constexpr double kToneHz = 440.0, kChirpLo = 500.0, kChirpHi = 4500.0, kChirpS = 2.0;
enum { kTone, kTone48, kChirp, kTiny, kUnloaded, kHigh };
static TestLib& testLib() {
    static TestLib t;
    if (t.lib->count) return t;
    t.add((int)(kSr * 6), (uint32_t)kSr, [](double s) { return std::sin(2 * M_PI * kToneHz * s); });
    t.add(96000, 48000, [](double s) { return std::sin(2 * M_PI * kToneHz * s); });
    t.add((int)(kSr * kChirpS), (uint32_t)kSr, [](double s) { return std::sin(2 * M_PI * (kChirpLo * s + 0.5 * (kChirpHi - kChirpLo) * s * s / kChirpS)); });
    t.add(40, (uint32_t)kSr, [](double) { return 1.0; });
    t.add(40, (uint32_t)kSr, [](double) { return 1.0; });
    t.lib->items[kUnloaded].data = nullptr;
    t.add((int)(kSr * 2), (uint32_t)kSr, [](double s) { return std::sin(2 * M_PI * 18000.0 * s); });
    return t;
}
struct Values {   // the defaults, with a few set
    int16_t v[grain::kParams];
    Values(std::initializer_list<std::pair<int, int>> set) {
        for (int i = 0; i < grain::kParams; ++i) v[i] = kDesc.params[i].def;
        for (const auto& s : set) v[s.first] = (int16_t)s.second;
    }
};
using namespace engines::grain;
// A plain steady cloud on `sample`: nothing random but what the test sets.
static Values steady(int sample) {
    return Values({{SAMPLE, sample}, {POSITION, 250}, {SPRAY, 0}, {SCAN, 0}, {SIZE, 100}, {DENSITY, 700}, {REVERSE, 0}, {DETUNE, 0}, {SHIMMER, 0},
                   {WIDTH, 0}, {ATTACK, 0}, {DECAY, 1000}, {SUSTAIN, 1000}, {RELEASE, 200}});
}
static void strike(enginehost::Lane& L, uint8_t vel, int note, uint16_t gate = 96, int8_t detune = 0) {
    NoteEvent ev{};
    ev.lane = L.lane; ev.step = core::kNoStep; ev.note = (int8_t)note; ev.vel = vel; ev.ratchet = 1; ev.gate = gate; ev.detune = detune;
    kDesc.start(L.voice, L.patch, ev, L.ctx);
}
static std::vector<float> held(const Values& p, int note, double msLong, int8_t detune = 0, const ModIn* mod = nullptr) {
    enginehost::Lane L(kDesc, p.v, 0, testLib().lib.get());
    if (mod) L.mod = *mod;
    strike(L, 127, note, 96, detune);
    std::vector<float> x((size_t)ms(msLong), 0.0f);
    L.render(x.data(), (int)x.size());
    return x;
}

static void testDescriptor() {
    CHECK(engines::find(core::unit::Grain) == &kDesc);
    checkDescriptor(kDesc);
    CHECK(kDesc.nParams == grain::kParams);
    CHECK((kDesc.flags & kChords) && (kDesc.flags & kNeedsSamples) && !(kDesc.flags & kMono) && !(kDesc.flags & kOneObject) && kDesc.arenaBytes == 0);
    for (int i = 0; i < kPresetCount; ++i)
        for (int k = 0; k < kDesc.nParams; ++k) CHECK(kDesc.params[k].lo <= kPresets[i].v[k] && kPresets[i].v[k] <= kDesc.params[k].hi);
    std::vector<IdRow> r;
    for (int i = 0; i < kDesc.nParams; ++i) r.push_back({"grain." + std::to_string(i), kDesc.params[i].name});
    const std::string e = checkIdList(here() + "/../core/ids/grain.ids", r);
    if (!e.empty()) std::printf("FAIL %s\n", e.c_str());
    CHECK(e.empty());
}

static void testPreset(const Bound& b, bool update) {
    const int16_t* pr = presetValues(kDesc, b.name);
    CHECK(pr != nullptr);
    if (!pr) return;
    const std::vector<float> x = enginehost::hitOnce(kDesc, pr, ms(4000));
    enginehost::Lane L(kDesc, pr);
    const double tail = kDesc.tail(L.patch);
    int at = 0;
    const double peak = lineDb(peakOf(x, &at)), cent = centroid(x, ms(200)), dec = decay60(x);
    std::printf("  %-8s peak %6.2f dBFS at %5.0f ms  centroid %6.0f Hz  decay %5.0f ms (descriptor %5.0f)  %.2f u\n", b.name, peak, at * 1000.0 / kSr, cent,
                dec * 1000, tail * 1000, kDesc.cost(L.patch));
    CHECK_IN(peak, b.peakLo, b.peakHi, "peak dBFS");
    CHECK_IN(cent, b.centLo, b.centHi, "centroid Hz");
    CHECK_IN(dec * 1000.0, b.decayLo, b.decayHi, "decay ms");
    CHECK_IN(dec, 0.9 * tail, 1.1 * tail, "decay against the descriptor");
    checkHit(kDesc, pr, x, dec, tail, grain::kDeclickMs);
    checkGolden(fileName(b.name), x, tail, update);
}

// Every grain plays the note's pitch: across notes, sample rates, TUNE, a detuned hit, a root in the tags, and past the fastest read (by octaves).
static void testPitch() {
    Values p = steady(kTone);
    p.v[SIZE] = 1000; p.v[DENSITY] = 0;   // one long grain: a frozen cloud repeats at its grain rate, so its lines sit on that, not on the note
    const int a = ms(100), n = ms(500);
    for (int note : {36, 48, 60, 67, 72, 84})
        CHECK_IN(std::fabs(cents(strongestHz(held(p, note, 800), a, n), kToneHz * std::pow(2.0, (note - 60) / 12.0))), 0, 12, "cents off the note");
    Values t = p;
    t.v[SAMPLE] = kTone48;
    CHECK_IN(std::fabs(cents(strongestHz(held(t, 60, 800), a, n), kToneHz)), 0, 12, "a 48 kHz sample, cents off");
    CHECK_IN(cents(strongestHz(held(p, 60, 800, 50), a, n), kToneHz), 35, 65, "detune +50, cents");
    t = p;
    t.v[TUNE] = -70;
    CHECK_IN(cents(strongestHz(held(t, 60, 800), a, n), kToneHz), -712, -688, "TUNE -7.0 semitones, cents");
    CHECK_IN(std::fabs(cents(strongestHz(held(p, 96, 800), a, n), kToneHz * 4)), 0, 12, "note 96 (8x) folds to 4x, cents off");
    // the root: an A tagged for a pitched role plays C at note 60 (the nearer way, +3), a drum keeps its own pitch
    TestLib& lib = testLib();
    app::SampleItem& it = lib.lib->items[kTone];
    it.root = 69;
    it.role = (uint8_t)app::Role::Pad;
    CHECK_IN(cents(strongestHz(held(p, 60, 800), a, n), kToneHz), 288, 312, "root A4 on a pad: up to C, cents");
    it.role = (uint8_t)app::Role::Kick;
    CHECK_IN(std::fabs(cents(strongestHz(held(p, 60, 800), a, n), kToneHz)), 0, 12, "a drum's root is not used, cents off");
    it.root = it.role = 0;
    t = p;
    t.v[SHIMMER] = 1000;
    CHECK_IN(std::fabs(cents(strongestHz(held(t, 60, 800), a, n), kToneHz * 2)), 0, 12, "SHIMMER 100%: the octave, cents off");
}

// What a grain pitched up holds above the top of the band is gone, not folded back as a false tone.
static void testPitchedUp() {
    const auto rms = [](const std::vector<float>& x) { double e = 0; for (size_t i = (size_t)ms(100); i < x.size(); ++i) e += (double)x[i] * x[i]; return std::sqrt(e); };
    for (int shimmer : {0, 1000}) {   // by TUNE, or by SHIMMER
        Values p = steady(kTone);
        p.v[SHIMMER] = (int16_t)shimmer; p.v[TUNE] = shimmer ? 0 : 120;
        const double kept = rms(held(p, 60, 400));
        p.v[SAMPLE] = kHigh;
        CHECK_IN(rms(held(p, 60, 400)) / kept, 0, 0.05, "18 kHz an octave up, folded to 8.1 kHz, against 440 Hz an octave up");
    }
}

// The chirp says where the cloud reads: its pitch is the place.
static void testPlace() {
    Values p = steady(kChirp);
    p.v[SIZE] = 60;
    const int n = ms(100);
    auto placeAt = [&](const std::vector<float>& x, double t) { return (strongestHz(x, ms(t), n) - kChirpLo) / (kChirpHi - kChirpLo); };   // 0..1 of the sample
    for (int pos : {100, 500, 900}) {
        p.v[POSITION] = (int16_t)pos;
        const std::vector<float> x = held(p, 60, 1000);
        CHECK_IN(placeAt(x, 200) - pos * 0.001, -0.02, 0.04, "POSITION: place off the knob");
        CHECK_IN(std::fabs(placeAt(x, 800) - placeAt(x, 200)), 0, 0.01, "SCAN 0 holds the place");
    }
    p.v[POSITION] = 100;
    p.v[SCAN] = 1000;
    for (int note : {60, 67}) {   // the sample at its own speed, whatever the pitch: 0.6 s is 0.3 of it
        const std::vector<float> x = held(p, note, 1000);
        const double up = std::pow(2.0, (note - 60) / 12.0);
        const double a = (strongestHz(x, ms(200), n) / up - kChirpLo) / (kChirpHi - kChirpLo), b = (strongestHz(x, ms(800), n) / up - kChirpLo) / (kChirpHi - kChirpLo);
        CHECK_IN(b - a, 0.26, 0.34, "SCAN 100%: the place moves at the sample's speed");
    }
    p.v[SCAN] = -2000;   // back round past the start
    CHECK_IN(placeAt(held(p, 60, 1000), 400), 0.55, 0.75, "SCAN -200% wraps to the end");
    // a listen moves the cloud, not the knob
    ModIn mod{};
    mod.listen[0] = 0.5f;
    p.v[SCAN] = 0;
    CHECK_IN(placeAt(held(p, 60, 1000, 0, &mod), 200), 0.58, 0.64, "POSITION's listen at +0.5");
    // one long grain backwards: the chirp falls
    Values one = steady(kChirp);
    one.v[SIZE] = 1000; one.v[DENSITY] = 0;
    const std::vector<float> fwd = held(one, 60, 1000);
    one.v[REVERSE] = 1000;
    const std::vector<float> back = held(one, 60, 1000);
    CHECK(strongestHz(fwd, ms(700), n) > strongestHz(fwd, ms(100), n) * 1.3);
    CHECK(strongestHz(back, ms(100), n) > strongestHz(back, ms(700), n) * 1.3);
    CHECK_IN(std::fabs(cents(pitchHz(back, 0.7, 0.8), pitchHz(fwd, 0.2, 0.3))), 0, 10, "a reversed grain reads the same piece, cents");
}

// DENSITY from gaps to a smooth sheet, and never louder than full scale: grains that add in phase are the worst case.
static void testDensity() {
    Values p = steady(kTone);
    p.v[SIZE] = 40;
    auto quiet = [&](const std::vector<float>& x) {   // share of 2 ms frames under -40 dB
        int q = 0, n = 0;
        for (int i = ms(100); i + ms(2) < (int)x.size(); i += ms(2), ++n) {
            double pk = 0;
            for (int j = i; j < i + ms(2); ++j) pk = std::fmax(pk, std::fabs(x[(size_t)j]));
            q += pk < 0.01 * 0.5;
        }
        return q / (double)n;
    };
    p.v[DENSITY] = 0;
    CHECK_IN(quiet(held(p, 60, 1500)), 0.7, 0.85, "DENSITY 0: a quarter sounds");
    p.v[DENSITY] = 654;   // an overlap of two: the windows add to one
    const std::vector<float> two = held(p, 60, 1500);
    CHECK_IN(quiet(two), 0, 0, "DENSITY at two grains: no gap");
    for (int k = 0; k <= 1000; k += 100) {
        p.v[DENSITY] = (int16_t)k;
        CHECK_IN(dbfs(peakOf(held(p, 60, 1000))), -18, -0.1, "a full-scale tone's cloud, dBFS");
    }
    const double before = peakOf(held(p, 60, 500));
    p.v[GAIN] = 120;
    CHECK_IN(dbfs(peakOf(held(p, 60, 500))) - dbfs(before), 11.9, 12.1, "GAIN +12 dB");
}

static void testStereo() {
    Values p = steady(kTone);
    p.v[SPRAY] = 300;
    auto run = [&](std::vector<float>& l, std::vector<float>& r) {
        enginehost::Lane L(kDesc, p.v, 0, testLib().lib.get());
        strike(L, 127, 60);
        l.assign((size_t)ms(500), 0.0f); r = l;
        void* vs[1] = {L.voice};
        for (int i = 0; i + enginehost::kSeg <= (int)l.size(); i += enginehost::kSeg) kDesc.render(vs, 1, L.patch, L.mod, l.data() + i, r.data() + i, enginehost::kSeg);
    };
    std::vector<float> l, r;
    p.v[WIDTH] = 0;
    run(l, r);
    CHECK(l == r);
    const std::vector<float> mono = held(p, 60, 500);
    p.v[WIDTH] = 1000;
    run(l, r);
    double diff = 0, sum = 0;
    for (size_t i = 0; i + enginehost::kSeg <= l.size(); ++i) { diff = std::fmax(diff, std::fabs(l[i] - r[i])); sum = std::fmax(sum, std::fabs(0.5 * (l[i] + r[i]) - mono[i])); }
    CHECK(diff > 0.1);
    CHECK_IN(sum, 0, 1e-5, "the two sides add to the centre's");
    CHECK(peakOf(l) < 1.0 && peakOf(r) < 1.0);
}

// SUSTAIN holds until release(), RELEASE ends it; gate 0 rings as a one-shot.
static void testGate() {
    Values p = steady(kTone);
    p.v[SUSTAIN] = 500; p.v[DECAY] = 300;
    enginehost::Lane L(kDesc, p.v, 0, testLib().lib.get());
    strike(L, 127, 60);
    std::vector<float> x((size_t)ms(3000), 0.0f);
    CHECK(L.render(x.data(), (int)x.size()) != 0);
    kDesc.release(L.voice);
    std::vector<float> rel((size_t)ms(600), 0.0f);
    int idleAt = -1;
    for (int i = 0; i + enginehost::kSeg <= (int)rel.size() && idleAt < 0; i += enginehost::kSeg) if (!L.render(rel.data() + i, enginehost::kSeg)) idleAt = i;
    CHECK_IN(idleAt * 1000.0 / kSr, 150, 250, "release to idle, ms (RELEASE 200)");
    strike(L, 127, 60, 0);
    std::vector<float> os((size_t)ms(1500), 0.0f);
    CHECK(L.render(os.data(), (int)os.size()) == 0);
}

// No sample, one not in memory yet, a number past the library, a sample shorter than a grain: silence or sound, never a bad read.
// A note that comes inside a control block finds the grains before it rendered to the block's end: they ring on from where they were heard
static void testCutInside() {
    for (int at = 1; at < lean::kCtl; ++at) {
        enginehost::Lane L(kDesc, steady(kTone).v, 0, testLib().lib.get());
        strike(L, 127, 60);
        std::vector<float> x((size_t)ms(300), 0.0f);
        const int cut = (int)ms(100) / lean::kCtl * lean::kCtl + at;
        L.render(x.data(), cut);
        kDesc.compile(steady(kUnloaded).v, L.ctx, L.patch);   // the new note itself is silent
        strike(L, 127, 60);
        L.render(x.data() + cut, (int)x.size() - cut);
        const auto bend = [&](int i) { return std::fabs(x[(size_t)i + 1] - 2.0f * x[(size_t)i] + x[(size_t)i - 1]); };
        float before = 0.0f;
        for (int i = cut - 1000; i < cut - 1; ++i) before = std::fmax(before, bend(i));
        CHECK(before > 0.0f);
        CHECK_IN(std::fmax(bend(cut - 1), bend(cut)) / before, 0, 1.5, "a note inside a control block leaves no step in what rings");
    }
}

static void testSamples() {
    for (int s : {(int)kUnloaded, 900}) {
        enginehost::Lane L(kDesc, steady(s).v, 0, testLib().lib.get());
        strike(L, 127, 60);
        std::vector<float> x((size_t)ms(50), 0.0f);
        CHECK(L.render(x.data(), (int)x.size()) == 0);
        CHECK(peakOf(x) == 0.0);
    }
    // the audio is taken at the note: a sample that loads after the patch was compiled plays on the next one
    TestLib& lib = testLib();
    enginehost::Lane late(kDesc, steady(kUnloaded).v, 0, lib.lib.get());
    lib.lib->items[kUnloaded].data = lib.audio[kUnloaded].data();
    strike(late, 127, 60);
    std::vector<float> y((size_t)ms(20), 0.0f);
    late.render(y.data(), (int)y.size());
    CHECK(peakOf(y) > 0.1);
    lib.lib->items[kUnloaded].data = nullptr;
    enginehost::Lane none(kDesc, steady(kTone).v, 0, lib.lib.get());   // no library at all
    none.ctx.samples = nullptr;
    kDesc.compile(steady(kTone).v, none.ctx, none.patch);
    strike(none, 127, 60);
    std::vector<float> z((size_t)ms(20), 0.0f);
    CHECK(none.render(z.data(), (int)z.size()) == 0 && peakOf(z) == 0.0);
}

// Any settings, any notes, any segment sizes, with the listens at any place: clean, under full scale, idle in the end. Under the sanitizers
// this is the bounds check on every read of the sample.
static void testAnything() {
    uint32_t s = 20261221;
    auto draw = [&](int lo, int hi) { return lo + (int)(dsp::xorshift(s) % (uint32_t)(hi - lo + 1)); };
    double top = 0;
    for (int run = 0; run < 400; ++run) {
        Values p({});
        for (int k = 0; k < grain::kParams; ++k) p.v[k] = (int16_t)(draw(0, 3) ? draw(kDesc.params[k].lo, kDesc.params[k].hi) : draw(0, 1) ? kDesc.params[k].hi : kDesc.params[k].lo);
        p.v[SAMPLE] = (int16_t)draw(kTone, kTiny);
        p.v[GAIN] = 0;
        p.v[DECAY] = (int16_t)draw(5, 400); p.v[ATTACK] = (int16_t)draw(0, 100); p.v[RELEASE] = (int16_t)draw(5, 300);
        enginehost::Lane L(kDesc, p.v, 0, testLib().lib.get());
        if (draw(0, 3) == 0) kDesc.shed(L.patch, (uint16_t)draw(0, 3));
        std::vector<float> x((size_t)ms(300), 0.0f);
        for (int i = 0; i < (int)x.size();) {
            if (draw(0, 400) == 0 || i == 0) {   // drawn one by one: the order of a call's arguments is the compiler's
                const int vel = draw(1, 127), note = draw(0, 127), lane = draw(0, 1), cents = draw(-128, 127);
                strike(L, (uint8_t)vel, note, (uint16_t)lane, (int8_t)cents);
            }
            if (draw(0, 60) == 0) kDesc.release(L.voice);
            for (float& m : L.mod.listen) if (draw(0, 20) == 0) m = (float)draw(-1000, 1000) * 0.001f;
            const int n = std::min(draw(1, 16), (int)x.size() - i);
            L.render(x.data() + i, n);
            i += n;
        }
        kDesc.release(L.voice);
        std::vector<float> rest((size_t)ms(2000), 0.0f);
        const uint32_t alive = L.render(rest.data(), (int)rest.size());
        CHECK(!alive);
        CHECK(allClean(x) && allClean(rest));
        top = std::fmax(top, peakOf(x));
    }
    std::printf("  400 random clouds: peak %.2f dBFS\n", dbfs(top));
    CHECK(top < 1.5);   // a note and the one it replaced, both at full scale; one alone is under it (testDensity)
}

static void testCostAndShed() {
    int16_t dense[grain::kParams];
    std::memcpy(dense, presetValues(kDesc, "FROST"), sizeof dense);
    dense[DENSITY] = 1000; dense[TUNE] = 120; dense[SHIMMER] = 0;   // the dearest: every grain an octave up, low-passed
    enginehost::Lane L(kDesc, dense);
    const float full = kDesc.cost(L.patch);
    CHECK_IN(full, 1.0, kMaxCost, "cost() at the densest cloud");
    kDesc.shed(L.patch, 1);
    const float linear = kDesc.cost(L.patch);
    CHECK(linear < full);
    kDesc.shed(L.patch, 3);
    CHECK_IN(kDesc.cost(L.patch), 0.3, 0.65 * full, "cost() with both rungs shed");
    const std::vector<float> x = enginehost::play(L, {{0, 127, 60}}, ms(300));
    CHECK(allClean(x) && peakOf(x) > 0.05);
}

int main() {
    const char* u = std::getenv("DBOY_UPDATE_GOLDEN");
    const bool update = u && *u && *u != '0';
    testDescriptor();
    std::printf("Grain presets (velocity 127, COLOUR neutral, built-in samples):\n");
    for (const Bound& b : kBounds) testPreset(b, update);
    testPitch();
    testPitchedUp();
    testPlace();
    testDensity();
    testStereo();
    testGate();
    testCutInside();
    testSamples();
    testAnything();
    testCostAndShed();
    std::printf("grain: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
