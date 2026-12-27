// Host tests for the Drum engine and the COLOUR stage (firmware/src/engines). The sound bounds are the demo deputy's, committed before the
// kernel (kBounds); the render goldens may only be pinned inside them.
//   tests/build/engines/drum_test                          check
//   DBOY_UPDATE_GOLDEN=1 tests/build/engines/drum_test     rewrite tests/engines/golden/*.wav (a change that MEANS to change the sound:
//                                                          say why in the pull request)
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../core/IdList.h"
#include "EngineHost.h"
#include "Measure.h"
#include "engines/Colour.h"
#include "engines/Drum.h"
#include "engines/Points.h"
#include "core/Registry.h"
#include "engines/Registry.h"

using namespace engines;

// ---------------------------------------------------------------------------------------------------------------------------------
struct Bound {
    const char* name;
    double peakLo, peakHi;       // dBFS at velocity 127
    double centLo, centHi;       // Hz, first 200 ms
    double pitchLo, pitchHi;     // Hz (0: no pitch bound)
    double pitchT0, pitchT1;     // seconds: the window the pitch is read in
    bool toneOnly;               // read the pitch with layer B muted (the snare's tone layer)
    double decayLo, decayHi;     // ms to -60 dB
    double peakWithinMs;         // 0: none
};
// Kick "settles at" is read 150 to 300 ms in; the tom's pitch 100 to 250 ms in.
static const Bound kBounds[] = {
    {"KICK",  -6.0, -0.5,   80,  400,  40,  70, 0.150, 0.300, false, 150, 600, 5},
    {"SNARE", -8.0, -0.5, 1500, 5000, 150, 250, 0.020, 0.100, true,  100, 350, 0},
    {"CLAP",  -8.0, -0.5, 1000, 3500,   0,   0, 0,     0,     false, 150, 500, 0},
    {"TOM",   -8.0, -0.5,  100,  600,  80, 250, 0.100, 0.250, false, 200, 800, 5},
};

static float tailOf(const int16_t* v) {
    alignas(16) unsigned char patch[cap::kPatchBytes];
    HitCtx ctx{kSr, nullptr, nullptr, nullptr};
    drum::kDesc.compile(v, ctx, patch);
    return drum::kDesc.tail(patch);
}

static void testRegistry() {
    for (int i = 0; i < engines::count(); ++i) {
        const EngineDesc* d = engines::at(i);
        CHECK(d && !core::isNone(d->id) && fitsCaps(*d) && engines::find(d->id) == d);
        for (int j = i + 1; j < engines::count(); ++j) CHECK(engines::at(j)->id != d->id);
    }
    CHECK(engines::find(core::unit::Drum) == &drum::kDesc);
    CHECK(engines::find(core::kNoUnit) == nullptr);
    CHECK(engines::find(core::unit::Colour) == nullptr);   // COLOUR is the shared stage, not an engine row
}

static void testDescriptor() {
    const EngineDesc& d = drum::kDesc;
    checkDescriptor(d);
    CHECK(d.nParams == drum::kParams);
    CHECK(d.flags & kOneObject);
    CHECK(d.flags & kMono);
    for (int i = 0; i < drum::kPresetCount; ++i)
        for (int k = 0; k < d.nParams; ++k) CHECK(d.params[k].lo <= drum::kPresets[i].v[k] && drum::kPresets[i].v[k] <= d.params[k].hi);
    CHECK_IN(drum::kDeclickMs, 1.0, 2.0, "declick ms");   // kernel bounds: the declick lasts 1 to 2 ms
    for (int i = 0; i < colour::kParams; ++i) CHECK(colour::kParamDefs[i].lo <= colour::kParamDefs[i].def && colour::kParamDefs[i].def <= colour::kParamDefs[i].hi);
    CHECK(colour::kPage.group == Group::Colour);
}

// The neutral COLOUR stage is exact: a lane through it is the voice sum, unchanged, on both sides.
static std::vector<float> throughNeutralColour(const std::vector<float>& x) {
    int16_t v[colour::kParams];
    for (int i = 0; i < colour::kParams; ++i) v[i] = colour::kParamDefs[i].def;
    colour::Patch p; colour::State s;
    colour::compile(v, kSr, p);
    colour::reset(s);
    CHECK(colour::neutral(p));
    std::vector<float> l(x.size(), 0.0f), r(x.size(), 0.0f);
    colour::process(s, p, kSr, x.data(), nullptr, l.data(), r.data(), (int)x.size());
    CHECK(std::memcmp(l.data(), x.data(), x.size() * sizeof(float)) == 0);
    CHECK(std::memcmp(r.data(), x.data(), x.size() * sizeof(float)) == 0);
    return l;
}

static void testPreset(const Bound& b, bool update) {
    const int16_t* pr = presetValues(drum::kDesc, b.name);
    CHECK(pr != nullptr);
    if (!pr) return;
    const int16_t* v = pr;
    const int n = ms(2000);
    const std::vector<float> x = throughNeutralColour(enginehost::hitOnce(drum::kDesc, v, n));
    const double tail = tailOf(v);

    int at = 0;
    const double peak = lineDb(peakOf(x, &at)), cent = centroid(x, ms(200)), dec = decay60(x);
    std::printf("  %-5s peak %6.2f dBFS at %5.2f ms  centroid %6.0f Hz (by magnitude %6.0f)  decay %5.0f ms (descriptor %5.0f)", b.name, peak, at * 1000.0 / kSr, cent, centroid(x, ms(200), true), dec * 1000, tail * 1000);
    CHECK_IN(peak, b.peakLo, b.peakHi, "peak dBFS");
    CHECK_IN(cent, b.centLo, b.centHi, "centroid Hz");
    CHECK_IN(dec * 1000.0, b.decayLo, b.decayHi, "decay ms");
    CHECK_IN(dec, 0.9 * tail, 1.1 * tail, "decay against the descriptor");
    if (b.peakWithinMs > 0) CHECK_IN(at * 1000.0 / kSr, 0, b.peakWithinMs, "peak at ms");

    if (b.pitchHi > 0) {
        std::vector<float> y = x;
        if (b.toneOnly) {
            int16_t w[drum::kParams];
            std::memcpy(w, v, sizeof w);
            w[drum::B_LEVEL] = 0;
            y = enginehost::hitOnce(drum::kDesc, w, n);
        }
        const double hz = pitchHz(y, b.pitchT0, b.pitchT1);
        std::printf("  pitch %5.1f Hz", hz);
        CHECK_IN(hz, b.pitchLo, b.pitchHi, "pitch Hz");
        if (std::strcmp(b.name, "KICK") == 0) CHECK(pitchHz(y, 0.0, 0.010) > hz * 1.5);   // the sweep comes down
    }
    if (std::strcmp(b.name, "SNARE") == 0) {
        double below, above;
        energySplit(x, ms(500), 400, 2000, below, above);
        std::printf("  energy <400 Hz %4.1f%%  >2 kHz %4.1f%%", below * 100, above * 100);
        CHECK_IN(below, 0.15, 1.0, "energy share below 400 Hz");
        CHECK_IN(above, 0.30, 1.0, "energy share above 2 kHz");
    }
    if (std::strcmp(b.name, "CLAP") == 0) {
        const std::vector<double> pk = peaksMs(x, 30);
        std::printf("  peaks");
        for (double t : pk) std::printf(" %.0f", t);
        std::printf(" ms");
        CHECK_IN((double)pk.size(), 3, 4, "clap peaks in 30 ms");
        for (size_t i = 1; i < pk.size(); ++i) CHECK_IN(pk[i] - pk[i - 1], 5, 15, "clap peak spacing ms");
    }
    std::printf("\n");

    checkHit(drum::kDesc, v, x, dec, tail, drum::kDeclickMs);
    // DRUM_DUMP=prefix: the raw float render of each preset, for comparing the host's with the WASM build's (tests/engines/CMakeLists.txt)
    if (const char* dump = std::getenv("DRUM_DUMP")) {
        if (FILE* f = std::fopen((std::string(dump) + "_" + b.name + ".f32").c_str(), "wb")) { std::fwrite(x.data(), sizeof(float), x.size(), f); std::fclose(f); }
    }
    {
        std::string name = b.name;
        for (char& c : name) c = (char)std::tolower((unsigned char)c);
        checkGolden("drum_" + name, x, tail, update);
    }
}

// The listen points move what they name, and nothing breaks at the ends of their range.
static void testListens() {
    const int16_t* v = presetValues(drum::kDesc, "TOM");
    const int n = ms(600);
    enginehost::Lane up(drum::kDesc, v);
    up.mod.listen[0] = 1.0f;   // PITCH +1 octave
    const std::vector<float> a = enginehost::play(up, {{0, 127, 60}}, n), base = enginehost::hitOnce(drum::kDesc, v, n);
    CHECK_IN(pitchHz(a, 0.1, 0.25) / pitchHz(base, 0.1, 0.25), 1.9, 2.1, "PITCH +1 ratio");
    enginehost::Lane longer(drum::kDesc, v);
    longer.mod.listen[1] = 1.0f;   // DECAY x2
    const std::vector<float> b = enginehost::play(longer, {{0, 127, 60}}, ms(1500));
    CHECK_IN(decay60(b) / decay60(base), 1.8, 2.2, "DECAY +1 ratio");
    for (float e : {-1.0f, 1.0f}) {
        enginehost::Lane L(drum::kDesc, v);
        for (float& l : L.mod.listen) l = e;
        CHECK(allClean(enginehost::play(L, {{0, 127, 60}}, n)));
    }
    // a lane key plays a pitch: note 72 is an octave above 60
    enginehost::Lane hi(drum::kDesc, v);
    const std::vector<float> c = enginehost::play(hi, {{0, 127, 72}}, n);
    CHECK_IN(pitchHz(c, 0.1, 0.25) / pitchHz(base, 0.1, 0.25), 1.9, 2.1, "note +12 ratio");
}

// Two lanes' noise differ (per-lane seed); shedding rung 0 drops the kick's click and keeps the body.
static void testLanesAndShed() {
    const int16_t* v = presetValues(drum::kDesc, "SNARE");
    enginehost::Lane a(drum::kDesc, v, 0), b(drum::kDesc, v, 1);
    const std::vector<float> x = enginehost::play(a, {{0, 127, 60}}, ms(100)), y = enginehost::play(b, {{0, 127, 60}}, ms(100));
    double d = 0;
    for (size_t i = 0; i < x.size(); ++i) d = std::fmax(d, std::fabs((double)x[i] - y[i]));
    CHECK(d > 0.05);
    enginehost::Lane k(drum::kDesc, presetValues(drum::kDesc, "KICK"));
    const float before = drum::kDesc.cost(k.patch);
    drum::kDesc.shed(k.patch, 1);
    CHECK(drum::kDesc.cost(k.patch) < before);
    const std::vector<float> z = enginehost::play(k, {{0, 127, 60}}, ms(300));
    CHECK(allClean(z));
    CHECK(centroid(z, ms(200)) < centroid(enginehost::hitOnce(drum::kDesc, presetValues(drum::kDesc, "KICK"), ms(300)), ms(200)));   // the click went
}

static void testColour() {
    const std::vector<float> x = enginehost::hitOnce(drum::kDesc, presetValues(drum::kDesc, "SNARE"), ms(400));
    const double c0 = centroid(x, ms(200));
    auto run = [&](std::initializer_list<std::pair<int, int16_t>> set, std::vector<float>& l, std::vector<float>& r) {
        int16_t v[colour::kParams];
        for (int i = 0; i < colour::kParams; ++i) v[i] = colour::kParamDefs[i].def;
        for (auto& kv : set) v[kv.first] = kv.second;
        colour::Patch p; colour::State s;
        colour::compile(v, kSr, p);
        colour::reset(s);
        colour::hit(s, p, 1.0f);
        l.assign(x.size(), 0.0f); r.assign(x.size(), 0.0f);
        for (size_t i = 0; i < x.size(); i += 16) colour::process(s, p, kSr, x.data() + i, nullptr, l.data() + i, r.data() + i, (int)std::min<size_t>(16, x.size() - i));
        return p;
    };
    std::vector<float> l, r;
    run({{colour::FILTER, -500}}, l, r);
    CHECK(centroid(l, ms(200)) < 0.5 * c0);
    CHECK(allClean(l));
    run({{colour::FILTER, 500}}, l, r);
    CHECK(centroid(l, ms(200)) > c0);
    run({{colour::FILTER, -600}, {colour::RESO, 1000}, {colour::ENV, 1000}}, l, r);
    CHECK(allClean(l));
    CHECK(peakOf(l) < 4.0);
    const colour::Patch pd = run({{colour::DRIVE, 1000}}, l, r);
    CHECK(pd.parts == colour::kDrive && allClean(l) && peakOf(l) <= 1.0 + 1e-6);
    // DRIVE keeps a sound's level when it knows it (LOUD): a steady tone from full scale to 40 dB under it, over the whole knob, within 2 dB (the
    // presets, as the ear weighs them: tools/sound_places.py check). Without LOUD it is one curve, and a quiet tone gains far more than a loud one.
    {
        const auto rms = [](const std::vector<float>& y) { double s = 0; for (float f : y) s += (double)f * f; return 10.0 * std::log10(s / (double)y.size()); };
        const auto moves = [&](int under, int drive, int loud) {
            std::vector<float> tone(4410), tl(tone.size()), tr(tone.size());
            for (size_t i = 0; i < tone.size(); ++i) tone[i] = (float)(std::sqrt(2.0) * std::pow(10.0, -under / 20.0) * std::sin(2 * M_PI * 220.0 * (double)i / kSr));
            int16_t v[colour::kParams] = {};
            v[colour::DRIVE] = (int16_t)drive; v[colour::LOUD] = (int16_t)loud;
            colour::Patch p; colour::State s;
            colour::compile(v, kSr, p);
            colour::reset(s);
            for (size_t i = 0; i + 16 <= tone.size(); i += 16) colour::process(s, p, kSr, tone.data() + i, nullptr, tl.data() + i, tr.data() + i, 16);
            return rms(tl) - rms(tone);
        };
        for (const int under : {3, 10, 20, 30, 40})
            for (int drive = 0; drive <= 1000; drive += 50) CHECK_IN(moves(under, drive, under), -2.0, 2.0, "DRIVE's level, matched");
        CHECK(moves(40, 1000, 0) - moves(3, 1000, 0) > 12.0);
        CHECK(colour::driveCut(0, 20) == 1.0f && colour::driveCut(500, 0) == colour::driveCut(500));
    }
    run({{colour::PAN, 1000}}, l, r);
    CHECK(peakOf(l) == 0.0 && peakOf(r) > 0.1);
    const colour::Patch pm = run({{colour::LEVEL, -600}}, l, r);
    CHECK(pm.gainL == 0.0f && peakOf(l) == 0.0);
    const colour::Patch ps = run({{colour::REVERB, 500}, {colour::DELAY, 250}}, l, r);
    CHECK(ps.sendReverb == 0.5f && ps.sendDelay == 0.25f && !ps.parts);
    CHECK(colour::cost(ps) == 0.0f);   // neutral (sends are the bus's) costs nothing
    // Each part bypasses on its own when neutral: setting one knob turns on exactly that part, and only it costs.
    {
        struct One { int param; int16_t value; uint8_t part; };
        const One ones[] = {{colour::FILTER, -300, colour::kFilter}, {colour::DRIVE, 500, colour::kDrive}, {colour::BITS, 500, colour::kBits},
                            {colour::RATE, 500, colour::kRate}, {colour::RESO, 800, 0}, {colour::ENV, 800, 0}, {colour::LEVEL, -60, 0},
                            {colour::PAN, 400, 0}, {colour::REVERB, 400, 0}, {colour::DELAY, 400, 0}};
        for (const One& o : ones) {
            std::vector<float> ol, orr;
            const colour::Patch p = run({{o.param, o.value}}, ol, orr);
            CHECK(p.parts == o.part);   // RESO and ENV alone do nothing: they only shape a running filter
            CHECK((colour::cost(p) > 0.0f) == (o.part != 0));
            CHECK(allClean(ol) && allClean(orr));
        }
        // a neutral part does nothing: with the others on, it changes no sample
        std::vector<float> a, b, ar, br;
        run({{colour::FILTER, -300}, {colour::DRIVE, 500}, {colour::RATE, 300}}, a, ar);
        run({{colour::FILTER, -300}, {colour::DRIVE, 500}, {colour::RATE, 300}, {colour::BITS, 0}}, b, br);
        CHECK(std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
    }
    // shed() takes bits, then rate, then filter quality; the filter itself, DRIVE and every note stay
    {
        std::vector<float> ol, orr;
        colour::Patch p = run({{colour::FILTER, -300}, {colour::ENV, 600}, {colour::DRIVE, 500}, {colour::BITS, 500}, {colour::RATE, 500}}, ol, orr);
        const uint8_t order[] = {colour::kBits, colour::kRate, colour::kFilterEnv};
        uint16_t mask = 0;
        float prev = colour::cost(p);
        CHECK_IN(prev, 0.25, 0.6, "COLOUR all parts units");
        for (int r = 0; r < colour::kShedRungs; ++r) {
            const uint8_t before = p.parts;
            mask |= (uint16_t)(1u << r);
            colour::shed(p, mask);
            CHECK((uint8_t)(before & ~p.parts) == order[r]);   // exactly the next part in the order, nothing else
            CHECK(colour::cost(p) < prev || order[r] == colour::kRate);   // (RATE works DRIVE out once a held sample: without it DRIVE costs more, and app/CostBridge.cpp keeps RATE)
            prev = colour::cost(p);
        }
        CHECK(p.parts == (colour::kFilter | colour::kDrive));
        CHECK(p.gainL > 0.0f && p.gainR > 0.0f);
    }
    // a dead filter's tail decays to zero, not to denormals
    {
        int16_t v[colour::kParams];
        for (int i = 0; i < colour::kParams; ++i) v[i] = colour::kParamDefs[i].def;
        v[colour::FILTER] = -300; v[colour::RESO] = 800;
        colour::Patch p; colour::State s;
        colour::compile(v, kSr, p);
        colour::reset(s);
        std::vector<float> in((size_t)ms(4000), 0.0f), ol(in.size(), 0.0f), orr(in.size(), 0.0f);
        in[0] = 1.0f;
        for (size_t i = 0; i < in.size(); i += 16) colour::process(s, p, kSr, in.data() + i, nullptr, ol.data() + i, orr.data() + i, 16);
        CHECK(allClean(ol));
        CHECK(std::fpclassify(s.fl.ic1) != FP_SUBNORMAL && std::fpclassify(s.fl.ic2) != FP_SUBNORMAL);
    }
}

// The parameter tables held to their committed id lists (tests/core/ids/*.ids; check_ids.py holds the lists to main's).
static void testIdLists() {
    auto rows = [](const char* unit, const ParamDef* p, int n) {
        std::vector<IdRow> r;
        for (int i = 0; i < n; ++i) {
            std::string name = p[i].name;
            for (char& c : name) if (c == ' ') c = '_';
            r.push_back({std::string(unit) + "." + std::to_string(i), name});
        }
        return r;
    };
    const std::string a = checkIdList(here() + "/../core/ids/drum.ids", rows("drum", drum::kDesc.params, drum::kDesc.nParams));
    const std::string b = checkIdList(here() + "/../core/ids/colour.ids", rows("colour", colour::kParamDefs, colour::kParams));
    if (!a.empty()) std::printf("FAIL %s\n", a.c_str());
    if (!b.empty()) std::printf("FAIL %s\n", b.c_str());
    CHECK(a.empty());
    CHECK(b.empty());
    checkPoints("sampler", engines::kSamplerPoints);   // (no engine of the registry: its test is nobody's, so its points are held here, beside COLOUR's knobs)
}

// An idle lane's COLOUR: the tail rings out exactly as zeros would, then the stage settles and a call touches no sample at all.
static void testColourIdle() {
    int16_t v[colour::kParams];
    for (int i = 0; i < colour::kParams; ++i) v[i] = colour::kParamDefs[i].def;
    v[colour::FILTER] = -400; v[colour::RESO] = 900; v[colour::DRIVE] = 300; v[colour::RATE] = 200;
    colour::Patch p;
    colour::compile(v, kSr, p);
    const std::vector<float> hit = enginehost::hitOnce(drum::kDesc, presetValues(drum::kDesc, "SNARE"), ms(300));
    const int tail = ms(2000), n = (int)hit.size() + tail;
    // reference: zeros fed through the stage; idle: nullptr after the hit
    colour::State a, b;
    colour::reset(a); colour::reset(b);
    std::vector<float> ra((size_t)n, 0.0f), la((size_t)n, 0.0f), rb((size_t)n, 0.0f), lb((size_t)n, 0.0f);
    std::vector<float> in((size_t)n, 0.0f);
    std::copy(hit.begin(), hit.end(), in.begin());
    for (int i = 0; i < n; i += 16) {
        const int m = std::min(16, n - i);
        colour::process(a, p, kSr, in.data() + i, nullptr, la.data() + i, ra.data() + i, m);
        colour::process(b, p, kSr, i < (int)hit.size() ? in.data() + i : nullptr, nullptr, lb.data() + i, rb.data() + i, m);
    }
    double d = 0;
    for (int i = 0; i < n; ++i) d = std::fmax(d, std::fabs((double)la[(size_t)i] - lb[(size_t)i]));
    CHECK_IN(d, 0, colour::kFade * 4.0, "idle lane against zeros fed through");
    CHECK(!colour::ringing(b));
    // settled: a call writes nothing (a poisoned buffer stays poisoned, so no sample loop ran)
    std::vector<float> pl(64, 7.0f), pr(64, 7.0f);
    colour::process(b, p, kSr, nullptr, nullptr, pl.data(), pr.data(), 64);
    bool untouched = true;
    for (int i = 0; i < 64; ++i) untouched = untouched && pl[(size_t)i] == 7.0f && pr[(size_t)i] == 7.0f;
    CHECK(untouched);
    // and a fresh lane that never sounded is idle from the start
    colour::State c;
    colour::reset(c);
    CHECK(!colour::ringing(c));
}

int main() {
    const char* u = std::getenv("DBOY_UPDATE_GOLDEN");
    const bool update = u && *u && *u != '0';
    testRegistry();
    testDescriptor();
    testIdLists();
    std::printf("Drum presets (velocity 127, COLOUR neutral):\n");
    for (const Bound& b : kBounds) testPreset(b, update);
    testListens();
    testLanesAndShed();
    testColour();
    testColourIdle();
    std::printf("drum: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
