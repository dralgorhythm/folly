// Host tests for PRISM, the macro oscillator (firmware/src/engines/Prism.cpp). The sound bounds are kBounds:
// the goldens may only be pinned inside them.
//   tests/build/engines/prism_test                          check
//   DBOY_UPDATE_GOLDEN=1 tests/build/engines/prism_test     rewrite tests/engines/golden/prism_*.wav (a change that MEANS to change the sound:
//                                                           add a line to the change manifest)
#include <algorithm>
#include <cstdlib>

#include <cstring>

#include "../core/IdList.h"
#include "EngineHost.h"
#include "audio/WaveBanks.h"
#include "Measure.h"
#include "app/OldLfo.h"
#include "engines/Prism.h"
#include "engines/PrismGrit.h"
#include "engines/Registry.h"

using namespace engines;
using prism::Param;

static double cents(double a, double b) { return 1200.0 * std::log2(a / b); }
static double tunedHz(const int16_t* v, int note = 60) { return 440.0 * std::pow(2.0, (v[prism::TUNE] * 0.1 + (note - 60) - 69.0) / 12.0); }

// The strongest spectral peak (a local maximum over +-3 bins) in [loHz, hiHz) over the first n samples.
static double strongestHz(const std::vector<float>& x, int n, double loHz, double hiHz) {
    const Spectrum s = spectrum(x, n);
    double best = 0, at = 0;
    for (size_t i = 3; i + 3 < s.mag.size(); ++i) {
        const double f = (double)i * s.hzPerBin;
        if (f < loHz || f >= hiHz || s.mag[i] <= best) continue;
        bool top = true;
        for (size_t j = i - 3; j <= i + 3 && top; ++j) if (j != i && s.mag[j] > s.mag[i]) top = false;
        if (top) { best = s.mag[i]; at = f; }
    }
    return at;
}
// Share of the energy (first n samples) within 40 cents of a harmonic of f0: what is left over is aliasing (fold-back) and noise.
static double harmonicShare(const std::vector<float>& x, int n, double f0) {
    const Spectrum s = spectrum(x, n);
    double tot = 0, on = 0;
    for (size_t i = 1; i < s.mag.size(); ++i) {
        const double f = (double)i * s.hzPerBin, p = s.mag[i] * s.mag[i];
        if (f < 0.5 * f0) continue;
        tot += p;
        const double h = std::round(f / f0);
        if (h >= 1 && std::fabs(cents(f, h * f0)) < 40) on += p;
    }
    return tot > 0 ? on / tot : 0;
}

struct Bound {
    const char* name;
    double peakLo, peakHi;   // dBFS at velocity 127
    double centLo, centHi;   // Hz, power-weighted, first 100 ms
    double decayLo, decayHi; // ms to -60 dB
};
static const Bound kBounds[] = {
    {"SAW BASS", -12, -1,   80,  900, 300,  700},
    {"PWM PAD",  -14, -1,  300, 2500, 1400, 2800},
    {"HYPER",    -12, -1,  500, 5000, 450,  900},
    {"GLASS",    -12, -1,  600, 5000, 250,  600},
    {"FOLD PLUCK", -12, -1, 300, 4000, 400,  900},
    {"CHIP ARP", -12, -1,  400, 6000, 450, 1000},
    {"DRAWBAR",  -12, -1,  200, 4000, 600, 1300},
    {"CHOIR",    -16, -1,  200, 3000, 1300, 2400},
    {"PD KEYS",  -12, -1,  150, 3000, 400, 1200},
};
// Nine models share the engine's WAV budget (kGoldenBytesPerEngine, 170 KiB): each golden keeps its first 0.2 s, the attack and the body.
// The exact tier (exact_engines.cpp) still hashes every preset's whole hit bit for bit.
constexpr double kGoldenSec = 0.2;

static float tailOf(const int16_t* v) {
    alignas(16) unsigned char patch[cap::kPatchBytes];
    HitCtx ctx{kSr, nullptr, nullptr, nullptr};
    prism::kDesc.compile(v, ctx, patch);
    return prism::kDesc.tail(patch);
}
static std::string fileName(const char* preset) {
    std::string n = std::string("prism_") + preset;
    for (char& c : n) c = c == ' ' ? '_' : (char)std::tolower((unsigned char)c);
    return n;
}
static void strikeEv(enginehost::Lane& L, uint8_t vel, int8_t note, uint16_t gate, int8_t detune = 0) {
    NoteEvent ev{};
    ev.lane = L.lane; ev.step = core::kNoStep; ev.note = note; ev.vel = vel; ev.ratchet = 1; ev.gate = gate; ev.detune = detune;
    L.d.start(L.voice, L.patch, ev, L.ctx);
}
static std::vector<int16_t> preset(const char* name) {
    const int16_t* p = presetValues(prism::kDesc, name);
    CHECK(p != nullptr);
    return p ? std::vector<int16_t>(p, p + prism::kParams) : std::vector<int16_t>(prism::kParams, 0);
}
// A plain voice for measuring the oscillator alone: no sub, no noise, the low-pass wide open with no envelope, a held one-shot second.
static std::vector<int16_t> plain(int model) {
    std::vector<int16_t> v(prism::kParams);
    for (int i = 0; i < prism::kParams; ++i) v[(size_t)i] = prism::kDesc.params[i].def;
    v[prism::MODEL] = (int16_t)model; v[prism::SUB] = 0; v[prism::NOISE] = 0;
    v[prism::CUTOFF] = 1000; v[prism::RESO] = 0; v[prism::FTYPE] = prism::kLp; v[prism::FENV] = 0; v[prism::KEYTRK] = 0; v[prism::VEL_CUT] = 0;
    v[prism::ATTACK] = 0; v[prism::DECAY] = 8000; v[prism::LFO_DEPTH] = 0;
    return v;
}

static void testRegistry() {
    CHECK(engines::find(core::unit::Prism) == &prism::kDesc);
    CHECK(prism::kDesc.id == core::unit::Prism);
    for (int i = 0; i < engines::count(); ++i)
        for (int j = i + 1; j < engines::count(); ++j) CHECK(engines::at(i)->id != engines::at(j)->id);
}

static void testDescriptor() {
    const EngineDesc& d = prism::kDesc;
    checkDescriptor(d);
    for (int i = 0; i < d.nParams; ++i) CHECK(retired(d.name, d.params[i].name) == app::isOldLfo(d.id, i));   // the knobs that left are the LFO that becomes a mover
    CHECK(d.nParams == prism::kParams);
    CHECK((d.flags & kChords) && (d.flags & kMono) && !(d.flags & kOneObject) && d.arenaBytes == 0);
    for (int i = 0; i < prism::kPresetCount; ++i)
        for (int k = 0; k < d.nParams; ++k) CHECK(d.params[k].lo <= prism::kPresets[i].v[k] && prism::kPresets[i].v[k] <= d.params[k].hi);
    CHECK_IN(prism::kDeclickMs, 1.0, 2.0, "declick ms");
    bool models[prism::kModelCount] = {};
    for (int i = 0; i < prism::kPresetCount; ++i) models[prism::kPresets[i].v[prism::MODEL]] = true;
    for (bool m : models) CHECK(m);   // a preset per model, so every model has a golden
}

static void testPreset(const Bound& b, bool update) {
    const std::vector<int16_t> pv = preset(b.name);
    const int16_t* v = pv.data();
    const std::vector<float> x = enginehost::hitOnce(prism::kDesc, v, ms(3500));
    const double tail = tailOf(v);
    int at = 0;
    const double peak = lineDb(peakOf(x, &at)), cent = centroid(x, ms(100)), dec = decay60(x);
    std::printf("  %-8s peak %6.2f dBFS at %6.2f ms  centroid %6.0f Hz  decay %5.0f ms (descriptor %5.0f)  cost %.2f u\n", b.name, peak,
                at * 1000.0 / kSr, cent, dec * 1000, tail * 1000, [&] { enginehost::Lane L(prism::kDesc, v); return prism::kDesc.cost(L.patch); }());
    CHECK_IN(peak, b.peakLo, b.peakHi, "peak dBFS");
    CHECK_IN(cent, b.centLo, b.centHi, "centroid Hz");
    CHECK_IN(dec * 1000.0, b.decayLo, b.decayHi, "decay ms");
    CHECK_IN(dec, 0.9 * tail, 1.1 * tail, "decay against the descriptor");
    checkHit(prism::kDesc, v, x, dec, tail, prism::kDeclickMs);
    if (const char* dump = std::getenv("PRISM_DUMP")) {   // the raw float render, for comparing the host's with the WASM build's
        if (FILE* f = std::fopen((std::string(dump) + "_" + fileName(b.name) + ".f32").c_str(), "wb")) { std::fwrite(x.data(), sizeof(float), x.size(), f); std::fclose(f); }
    }
    checkGolden(fileName(b.name), x, std::fmin(tail, kGoldenSec / 1.1), update);
}

// Every model plays the pitch it is given: the strongest peak of a plain voice sits on the tuned pitch, note +12 an octave up, and the detune
// moves it by its cents. (SUPERSAW at the centre only; WAVETABLE on the GLASS bank's sine frame; FORMANT's strongest peak is the harmonic
// nearest its first formant, so it is held to the nearest harmonic of the pitch.)
static double offPitch(int model, double f, double f0) {
    const double k = model == prism::kFormant ? std::fmax(1.0, std::round(f / f0)) : 1.0;
    return cents(f, k * f0);
}
static void testTuning() {
    for (int m = 0; m < prism::kModelCount; ++m) {
        std::vector<int16_t> v = plain(m);
        v[prism::SHAPE] = m == prism::kWavetable ? 0 : 400; v[prism::TIMBRE] = 0; v[prism::MORPH] = 0;
        for (int note : {48, 60, 72}) {
            enginehost::Lane L(prism::kDesc, v.data());
            const double f = strongestHz(enginehost::play(L, {{0, 127, (int8_t)note}}, ms(500)), ms(500), 30, 20000);
            const double off = offPitch(m, f, tunedHz(v.data(), note));
            if (std::fabs(off) > 25) std::printf("  model %d note %d: strongest %.1f Hz\n", m, note, f);
            CHECK_IN(std::fabs(off), 0, 25, "cents off the tuned pitch");
        }
        enginehost::Lane up(prism::kDesc, v.data());
        strikeEv(up, 127, 60, 0, 50);
        std::vector<float> ux((size_t)ms(500), 0.0f);
        up.render(ux.data(), (int)ux.size());
        CHECK_IN(std::fabs(offPitch(m, strongestHz(ux, ms(500), 30, 20000), tunedHz(v.data())) - 50), 0, 15, "detune +50 cents");
    }
}

// The steps are band-limited: a bright high note keeps nearly all its energy on its harmonics (fold-back would land between them).
static void testBandLimit() {
    struct Case { int model; int16_t shape, timbre, morph; double min; const char* what; };
    const Case cases[] = {
        {prism::kVa, 500, 0, 0, 0.995, "VA saw"},     {prism::kVa, 1000, 0, 0, 0.99, "VA narrow pulse"}, {prism::kVa, 500, 0, 700, 0.97, "VA hard sync"},
        {prism::kPwm, 600, 0, 0, 0.99, "PWM pulse"}, {prism::kWavetable, 900, 1000, 0, 0.97, "WAVETABLE DIGI"},
        {prism::kFold, 0, 1000, 0, 0.97, "FOLD sine folded"}, {prism::kFold, 1000, 1000, 500, 0.97, "FOLD triangle"},
        {prism::kChip, 100, 0, 0, 0.99, "CHIP 12.5% pulse"}, {prism::kChip, 1000, 0, 0, 0.97, "CHIP 4-bit tri"},
        {prism::kAdditive, 1000, 1000, 500, 0.99, "ADDITIVE all partials"}, {prism::kFormant, 500, 1000, 0, 0.97, "FORMANT I, shifted up"},
    };
    for (const Case& c : cases) {
        std::vector<int16_t> v = plain(c.model);
        v[prism::SHAPE] = c.shape; v[prism::TIMBRE] = c.timbre; v[prism::MORPH] = c.morph;
        v[prism::TUNE] = 960;   // MIDI 96, 2.1 kHz: harmonics past the 10th fold back without band-limiting
        const std::vector<float> x = enginehost::hitOnce(prism::kDesc, v.data(), ms(400));
        CHECK(allClean(x));
        const double share = harmonicShare(x, ms(400), tunedHz(v.data()));
        std::printf("  band limit %-16s %.4f of the energy on harmonics\n", c.what, share);
        CHECK_IN(share, c.min, 1.0, c.what);
    }
}

// Every model at the ends of every macro and listen, with resonance and drive up, stays clean and under 0 dBFS; the macros move the sound.
static void testMacros() {
    for (int m = 0; m < prism::kModelCount; ++m)
        for (int16_t s : {0, 500, 1000})
            for (int16_t t : {0, 1000})
                for (int16_t mo : {0, 1000}) {
                    std::vector<int16_t> v = plain(m);
                    v[prism::SHAPE] = s; v[prism::TIMBRE] = t; v[prism::MORPH] = mo; v[prism::SUB] = 1000; v[prism::NOISE] = 300;
                    v[prism::RESO] = 1000; v[prism::DRIVE] = 1000; v[prism::FTYPE] = (int16_t)((s / 500 + t / 1000) % prism::kFilterTypes);
                    v[prism::CUTOFF] = 500; v[prism::FENV] = 1000; v[prism::DECAY] = 600;
                    const std::vector<float> x = enginehost::hitOnce(prism::kDesc, v.data(), ms(700));
                    CHECK(allClean(x));
                    CHECK_IN(lineDb(peakOf(x)), -60, 0, "peak at the macros' ends");
                }
    struct Move { int model; Param p; int16_t lo, hi; const char* what; };
    const Move moves[] = {
        {prism::kVa, prism::SHAPE, 0, 600, "VA triangle to square brightens"},   {prism::kVa, prism::MORPH, 0, 800, "VA sync brightens"},
        {prism::kPwm, prism::SHAPE, 0, 900, "PWM narrowing brightens"},          {prism::kSupersaw, prism::SHAPE, 0, 1000, "SUPERSAW spread"},
        {prism::kWavetable, prism::TIMBRE, 0, 1000, "WAVETABLE position brightens"}, {prism::kFold, prism::TIMBRE, 0, 800, "FOLD folding brightens"},
        {prism::kChip, prism::SHAPE, 600, 100, "CHIP narrowing brightens"},       {prism::kAdditive, prism::TIMBRE, 0, 1000, "ADDITIVE tilt brightens"},
        {prism::kFormant, prism::TIMBRE, 0, 1000, "FORMANT shift brightens"},
    };
    for (const Move& mv : moves) {
        std::vector<int16_t> v = plain(mv.model);
        v[prism::TIMBRE] = mv.model == prism::kSupersaw ? 1000 : 0;
        if (mv.model == prism::kWavetable) v[prism::SHAPE] = 900;   // DIGI: the sync series
        v[mv.p] = mv.lo;
        const std::vector<float> a = enginehost::hitOnce(prism::kDesc, v.data(), ms(300));
        v[mv.p] = mv.hi;
        const std::vector<float> b = enginehost::hitOnce(prism::kDesc, v.data(), ms(300));
        const double ca = centroid(a, ms(250)), cb = centroid(b, ms(250));
        std::printf("  %-32s centroid %6.0f -> %6.0f Hz\n", mv.what, ca, cb);
        if (mv.p == prism::SHAPE && mv.model == prism::kSupersaw) {   // spread: the same brightness, but no longer one clean harmonic series
            CHECK(harmonicShare(b, ms(250), tunedHz(v.data())) < harmonicShare(a, ms(250), tunedHz(v.data())) - 0.05);
        } else {
            CHECK(cb > 1.15 * ca);
        }
    }
}

// The listen points move what they name; nothing breaks at their ends or while they move.
static void testListens() {
    const std::vector<int16_t> gv = preset("GLASS");
    const int16_t* g = gv.data();
    const double c0 = centroid(enginehost::hitOnce(prism::kDesc, g, ms(200)), ms(150));
    {
        std::vector<int16_t> dark = gv;
        dark[prism::CUTOFF] = 450;   // a darker GLASS, so opening the filter is heard
        const double cd = centroid(enginehost::hitOnce(prism::kDesc, dark.data(), ms(200)), ms(150));
        enginehost::Lane open(prism::kDesc, dark.data());   // CUTOFF up: brighter
        open.mod.listen[2] = 0.5f;
        CHECK(centroid(enginehost::play(open, {{0, 127, 60}}, ms(200)), ms(150)) > 1.15 * cd);
    }
    enginehost::Lane hi(prism::kDesc, g);     // TIMBRE to the top: a later frame, brighter
    hi.mod.listen[0] = 1.0f;
    CHECK(centroid(enginehost::play(hi, {{0, 127, 60}}, ms(200)), ms(150)) > 1.1 * c0);
    enginehost::Lane shortD(prism::kDesc, g); // DECAY -1: an eighth of the time
    shortD.mod.listen[3] = -1.0f;
    CHECK(decay60(enginehost::play(shortD, {{0, 127, 60}}, ms(2000))) < 0.3 * decay60(enginehost::hitOnce(prism::kDesc, g, ms(2000))));
    for (float e : {-1.0f, 1.0f})
        for (int p = 0; p < prism::kPresetCount; ++p) {
            enginehost::Lane L(prism::kDesc, prism::kPresets[p].v);
            for (float& l : L.mod.listen) l = e;
            const std::vector<float> x = enginehost::play(L, {{0, 127, 60}}, ms(500));
            CHECK(allClean(x));
            CHECK_IN(lineDb(peakOf(x)), -80, 0, "peak with every listen at an end");
        }
    for (int p = 0; p < prism::kPresetCount; ++p) {   // TIMBRE, MORPH and CUTOFF moving (Smooth) stay clean and step-free
        enginehost::Lane L(prism::kDesc, prism::kPresets[p].v);
        L.strike(127);
        std::vector<float> out((size_t)(ms(400) / enginehost::kSeg * enginehost::kSeg), 0.0f);
        for (int i = 0; i < (int)out.size(); i += enginehost::kSeg) {
            const float t = (float)i / (float)out.size();
            L.mod.listen[0] = 2.0f * t - 1.0f;
            L.mod.listen[1] = 1.0f - 2.0f * t;
            L.mod.listen[2] = 0.6f * t - 0.3f;
            L.render(out.data() + i, enginehost::kSeg);
        }
        CHECK(allClean(out));
        CHECK_IN(maxJump(out, 1, (int)out.size()), 0, 0.6, "largest step under moving TIMBRE, MORPH and CUTOFF");
    }
}

// SUSTAIN above 0 holds a gated note until release(), which then falls over RELEASE; gate 0 (the engine decides) rings as a one-shot.
static void testGate() {
    std::vector<int16_t> v = preset("PWM PAD");
    v[prism::SUSTAIN] = 600; v[prism::RELEASE] = 300; v[prism::DECAY] = 400;
    enginehost::Lane L(prism::kDesc, v.data());
    strikeEv(L, 127, 60, 96);
    std::vector<float> held((size_t)ms(1500), 0.0f);
    L.render(held.data(), (int)held.size());
    double late = 0;
    for (size_t i = held.size() - (size_t)ms(100); i < held.size(); ++i) late = std::fmax(late, std::fabs(held[i]));
    CHECK_IN(dbfs(late) - dbfs(peakOf(held)), -12, 0, "held note at 1.5 s against its peak, dB (SUSTAIN 600)");
    prism::kDesc.release(L.voice);
    std::vector<float> rel((size_t)ms(800), 0.0f);
    int idleAt = -1;
    for (int i = 0; i < (int)rel.size(); i += enginehost::kSeg)
        if (!L.render(rel.data() + i, enginehost::kSeg)) { idleAt = i; break; }
    CHECK(idleAt > 0);
    CHECK_IN(idleAt * 1000.0 / kSr, 220, 500, "release to idle, ms (RELEASE 300)");
    CHECK(allClean(rel));
    enginehost::Lane one(prism::kDesc, v.data());   // gate 0: a one-shot, idle after its decay even with SUSTAIN set
    strikeEv(one, 127, 60, 0);
    std::vector<float> os((size_t)ms(1500), 0.0f);
    CHECK(one.render(os.data(), (int)os.size()) == 0);
    // SUSTAIN 0 with a long DECAY: RING ignores the gate-off (still sounding 300 ms on); GATE releases there, as CATHODE does
    for (int g = 0; g < 2; ++g) {
        std::vector<int16_t> p = v;
        p[prism::SUSTAIN] = 0; p[prism::DECAY] = 3000; p[prism::RELEASE] = 20; p[prism::GATE] = (int16_t)g;
        enginehost::Lane G(prism::kDesc, p.data());
        strikeEv(G, 127, 60, 96);
        std::vector<float> a((size_t)ms(400), 0.0f), b((size_t)ms(300), 0.0f);
        G.render(a.data(), (int)a.size());
        prism::kDesc.release(G.voice);
        const uint32_t alive = G.render(b.data(), (int)b.size());
        if (g) CHECK(alive == 0);
        else CHECK_IN(dbfs(peakOf(b)) - dbfs(peakOf(a)), -12, 0, "GATE RING: SUSTAIN 0 rings on past the gate-off, dB");
    }
}

// STACK: SUPERSAW as CATHODE's unison. A stack of three squares keeps a square's odd series (SUPERSAW's own saws would add the even
// harmonics), and its detune beats: the 20 ms level swings, where an undetuned stack holds still.
static void testStack() {
    std::vector<int16_t> v = plain(prism::kSupersaw);
    v[prism::STACK] = 3; v[prism::TIMBRE] = 667; v[prism::MORPH] = 1000; v[prism::SHAPE] = 0; v[prism::SUSTAIN] = 1000;
    v[prism::CUTOFF] = 1000;
    auto swing = [&](const std::vector<int16_t>& p) {   // the largest step between neighbouring 20 ms levels (the one-shot's decay is slow)
        enginehost::Lane L(prism::kDesc, p.data());
        const std::vector<float> x = enginehost::play(L, {{0, 127, 60}}, ms(1000));
        double prev = 0, most = 0;
        for (int at = ms(200); at + ms(20) <= ms(1000); at += ms(20)) {
            double a = 0; for (int i = at; i < at + ms(20); ++i) a += (double)x[(size_t)i] * x[(size_t)i];
            const double db = 10.0 * std::log10(a);
            if (at > ms(200)) most = std::fmax(most, std::fabs(db - prev));
            prev = db;
        }
        return std::make_pair(most, x);
    };
    const auto still = swing(v);
    const double f0 = tunedHz(v.data());
    const Spectrum sp = spectrum(still.second, ms(1000));
    auto at = [&](double hz) { return sp.mag[(size_t)std::lround(hz / sp.hzPerBin)]; };
    CHECK_IN(20.0 * std::log10(at(2 * f0) / at(f0)), -200.0, -30.0, "STACK of squares: the second harmonic under the first, dB");
    CHECK_IN(still.first, 0.0, 0.5, "STACK undetuned: the level holds, dB per 20 ms");
    v[prism::SHAPE] = 300;   // 30 cents across the stack
    CHECK_IN(swing(v).first, 1.5, 100.0, "STACK detuned: the members beat, dB per 20 ms");
}
// STACK on WAVETABLE (STACK DET, STACK MIX): undetuned it holds still, detuned its reads of the table beat.
static void testTableStack() {
    std::vector<int16_t> v = plain(prism::kWavetable);
    v[prism::STACK] = 4; v[prism::STACK_MIX] = 1000; v[prism::STACK_DET] = 0; v[prism::SUSTAIN] = 1000; v[prism::CUTOFF] = 1000;
    auto swing = [&](const std::vector<int16_t>& p) {
        enginehost::Lane L(prism::kDesc, p.data());
        const std::vector<float> x = enginehost::play(L, {{0, 127, 60}}, ms(1000));
        double prev = 0, most = 0;
        for (int at = ms(200); at + ms(20) <= ms(1000); at += ms(20)) {
            double a = 0; for (int i = at; i < at + ms(20); ++i) a += (double)x[(size_t)i] * x[(size_t)i];
            const double db = 10.0 * std::log10(a + 1e-20);
            if (at > ms(200)) most = std::fmax(most, std::fabs(db - prev));
            prev = db;
        }
        return most;
    };
    CHECK_IN(swing(v), 0.0, 0.5, "table STACK undetuned: the level holds, dB per 20 ms");
    v[prism::STACK_DET] = 300;
    CHECK_IN(swing(v), 1.0, 100.0, "table STACK detuned: the members beat, dB per 20 ms");
}

// LFO SHAPE, as CATHODE's: TRI starts at 0 rising (as the sine does), SQR holds its top for the first half cycle.
static void testLfoShapes() {
    for (int sh : {(int)prism::kTri, (int)prism::kSquare}) {
        std::vector<int16_t> v = plain(prism::kAdditive);
        v[prism::SHAPE] = 0; v[prism::LFO_DEST] = prism::kToPitch; v[prism::LFO_DEPTH] = 1000; v[prism::LFO_RATE] = 50;   // 0.5 Hz, +-2 semitones
        v[prism::LFO_SHAPE] = (int16_t)sh;
        enginehost::Lane L(prism::kDesc, v.data());
        const std::vector<float> x = enginehost::play(L, {{0, 127, 60}}, ms(120));
        const double f0 = tunedHz(v.data()), want = sh == prism::kTri ? f0 : f0 * std::pow(2.0, 2.0 / 12.0);
        CHECK_IN(std::fabs(cents(strongestHz(x, ms(120), f0 * 0.7, f0 * 1.4), want)), 0, sh == prism::kTri ? 40 : 15,
                 sh == prism::kTri ? "LFO TRI: the first 120 ms sit near the note, cents" : "LFO SQR: the first half cycle sits 2 semitones up, cents");
    }
}

// GAIN: make-up after everything else, so +6 dB is twice the output and nothing else moves.
static void testGain() {
    std::vector<int16_t> v = plain(prism::kVa);
    enginehost::Lane A(prism::kDesc, v.data());
    const std::vector<float> a = enginehost::play(A, {{0, 127, 60}}, ms(200));
    v[prism::GAIN] = 60;
    enginehost::Lane B(prism::kDesc, v.data());
    const std::vector<float> b = enginehost::play(B, {{0, 127, 60}}, ms(200));
    double d = 0;
    for (size_t i = 0; i < a.size(); ++i) d = std::fmax(d, std::fabs((double)b[i] - 1.99526 * a[i]));
    CHECK_IN(d, 0.0, 1e-5, "GAIN 6 dB: the output times 1.995");
}

// O2 FINE: cents on top of O2 TUNE. TUNE 70 + FINE 10 is TUNE 71 (one tenth of a semitone); FINE 0 leaves TUNE alone.
static void testO2Fine() {
    auto run = [](int tune, int fine) {
        std::vector<int16_t> v = plain(prism::kVa);
        v[prism::O2_LEVEL] = 1000; v[prism::O2_TUNE] = (int16_t)tune; v[prism::O2_FINE] = (int16_t)fine;
        enginehost::Lane L(prism::kDesc, v.data());
        return enginehost::play(L, {{0, 127, 60}}, ms(200));
    };
    const std::vector<float> a = run(71, 0), b = run(70, 10), c = run(70, 0), d = run(70, 6);
    double ab = 0, cd = 0;
    for (size_t i = 0; i < a.size(); ++i) { ab = std::fmax(ab, std::fabs((double)a[i] - b[i])); cd = std::fmax(cd, std::fabs((double)c[i] - d[i])); }
    CHECK_IN(ab, 0.0, 1e-3, "O2 FINE 10 cents = one O2 TUNE step");
    CHECK(cd > 1e-3);   // O2 FINE 6 cents moves OSC 2
}

// OSC LEVEL: -60 dB is the noise alone (no pitch left), -6.02 dB halves the oscillator, 0 leaves the patch as it was.
static void testOscLevel() {
    auto run = [](int lvl, int noise) {
        std::vector<int16_t> v = plain(prism::kVa);
        v[prism::OSC_LEVEL] = (int16_t)lvl; v[prism::NOISE] = (int16_t)noise;
        enginehost::Lane L(prism::kDesc, v.data());
        return enginehost::play(L, {{0, 127, 60}}, ms(200));
    };
    const std::vector<float> full = run(0, 0), half = run(-60, 0), off = run(-600, 0), noise = run(-600, 1000);
    double hd = 0, pk = 0, nz = 0;
    for (size_t i = 0; i < full.size(); ++i) { hd = std::fmax(hd, std::fabs((double)half[i] - 0.5 * full[i])); pk = std::fmax(pk, std::fabs((double)off[i])); nz = std::fmax(nz, std::fabs((double)noise[i])); }
    CHECK_IN(hd, 0.0, 0.02, "OSC LEVEL -6 dB: the oscillator at half (the filter is linear at DRIVE 0)");
    CHECK_IN(pk, 0.0, 1e-6, "OSC LEVEL off, NOISE 0: silence");
    CHECK_IN(nz, 0.01, 2.0, "OSC LEVEL off, NOISE 1000: the noise alone");
}

// RING: a sine beside a sine a fifth up (ADDITIVE SHAPE 0 and O2 SHAPE -1000), fully rung, is their product: the sum and difference
// tones (f0 x 2.5 and x 0.5) stand over the fundamental, which RING 0 leads.
static void testRing() {
    auto run = [](int ring) {
        std::vector<int16_t> v = plain(prism::kAdditive);
        v[prism::SHAPE] = 0; v[prism::O2_LEVEL] = 1000; v[prism::O2_SHAPE] = -1000; v[prism::O2_TUNE] = 70; v[prism::RING] = (int16_t)ring;
        v[prism::CUTOFF] = 1000;
        enginehost::Lane L(prism::kDesc, v.data());
        return spectrum(enginehost::play(L, {{0, 127, 60}}, ms(300)), ms(300));
    };
    std::vector<int16_t> t = plain(prism::kAdditive);
    const double f0 = tunedHz(t.data()), f2 = f0 * std::pow(2.0, 7.0 / 12.0);
    auto at = [&](const Spectrum& s, double hz) { return s.mag[(size_t)std::lround(hz / s.hzPerBin)]; };
    const Spectrum r0 = run(0), r1 = run(1000);
    CHECK_IN(20.0 * std::log10(at(r0, f0) / (at(r0, f2 + f0) + 1e-12)), 30.0, 400.0, "RING 0: no sum tone, dB under the fundamental");
    CHECK_IN(20.0 * std::log10(at(r1, f2 + f0) / at(r1, f0)), 10.0, 400.0, "RING 1000: the sum tone over osc 1's fundamental, dB");
    CHECK_IN(20.0 * std::log10(at(r1, f2) / at(r0, f2)), -1.0, 1.0, "RING: OSC 2 plays on beside the product, dB");
}

// SUB TUNE: tenths of a semitone past SUB OCT. SUB OCT 1 with SUB TUNE 120 is SUB OCT 0, to the sample's float; 0 changes nothing.
static void testSubTune() {
    auto run = [](int oct, int tune) {
        std::vector<int16_t> v = plain(prism::kVa);
        v[prism::SUB] = 1000; v[prism::SUB_OCT] = (int16_t)oct; v[prism::SUB_TUNE] = (int16_t)tune;
        enginehost::Lane L(prism::kDesc, v.data());
        return enginehost::play(L, {{0, 127, 60}}, ms(200));
    };
    const std::vector<float> a = run(0, 0), b = run(1, 120), c = run(0, 70);
    double ab = 0, ac = 0;
    for (size_t i = 0; i < a.size(); ++i) { ab = std::fmax(ab, std::fabs((double)a[i] - b[i])); ac = std::fmax(ac, std::fabs((double)a[i] - c[i])); }
    CHECK_IN(ab, 0.0, 1e-3, "SUB TUNE +12 st under SUB OCT 1 = SUB OCT 0");
    CHECK(ac > 1e-2);   // SUB TUNE a fifth moves the sub
}

// SUB INV: the sub alone is the same sound turned over.
static void testSubInv() {
    auto run = [](int inv) {
        std::vector<int16_t> v = plain(prism::kVa);
        v[prism::OSC_LEVEL] = -600; v[prism::SUB] = 1000; v[prism::SUB_INV] = (int16_t)inv;
        enginehost::Lane L(prism::kDesc, v.data());
        return enginehost::play(L, {{0, 127, 60}}, ms(200));
    };
    const std::vector<float> a = run(0), b = run(1);
    double sum = 0, top = 0;
    for (size_t i = 0; i < a.size(); ++i) { sum = std::fmax(sum, std::fabs((double)a[i] + b[i])); top = std::fmax(top, std::fabs((double)a[i])); }
    CHECK(top > 1e-2);
    CHECK_IN(sum / top, 0.0, 1e-3, "SUB INV: the sub upside down, share left when added to itself");
}

// FILTER 2: an LP two octaves under filter 1 in series darkens the voice; beside it (PARALLEL) with BAL 1000 the voice is filter 2's
// alone, the same as in series when filter 1 is wide open; OFF changes nothing.
static void testFilter2() {
    auto run = [](int type, int cut, int route, int bal, int cutoff) {
        std::vector<int16_t> v = plain(prism::kVa);
        v[prism::CUTOFF] = (int16_t)cutoff;
        v[prism::F2_TYPE] = (int16_t)type; v[prism::F2_CUT] = (int16_t)cut; v[prism::F2_ROUTE] = (int16_t)route; v[prism::F2_BAL] = (int16_t)bal;
        enginehost::Lane L(prism::kDesc, v.data());
        return enginehost::play(L, {{0, 127, 60}}, ms(200));
    };
    const double c0 = centroid(run(0, 0, 0, 0, 800), ms(150)), c1 = centroid(run(1, -240, 0, 0, 800), ms(150));
    CHECK_IN(c1 / c0, 0.0, 0.85, "F2 LP two octaves under: the centroid falls");
    const std::vector<float> par = run(1, -240, 1, 1000, 800);
    CHECK_IN(centroid(par, ms(150)) / c1, 0.7, 1.4, "PARALLEL, BAL 1000: filter 2's colour");
}

// A chord is one voice per note (kChords): three voices of one lane render together, every one alive, the sum clean.
static void testChord() {
    const std::vector<int16_t> hv = preset("HYPER");
    alignas(16) unsigned char patch[cap::kPatchBytes];
    alignas(16) unsigned char voice[3][cap::kVoiceBytes] = {};
    HitCtx ctx{kSr, nullptr, nullptr, nullptr};
    prism::kDesc.compile(hv.data(), ctx, patch);
    const int8_t notes[3] = {60, 63, 67};
    void* vs[3];
    for (int k = 0; k < 3; ++k) {
        NoteEvent ev{};
        ev.step = core::kNoStep; ev.note = notes[k]; ev.vel = 110; ev.ratchet = 1;
        prism::kDesc.start(voice[k], patch, ev, ctx);
        vs[k] = voice[k];
    }
    ModIn mod{};
    std::vector<float> out((size_t)(ms(300) / enginehost::kSeg * enginehost::kSeg), 0.0f);
    uint32_t alive = 0;
    for (int i = 0; i < (int)out.size(); i += enginehost::kSeg) alive = prism::kDesc.render(vs, 3, patch, mod, out.data() + i, nullptr, enginehost::kSeg);
    CHECK(alive == 7u);
    CHECK(allClean(out));
    CHECK_IN(dbfs(peakOf(out)), -12, -0.3, "a three-note chord's peak");
}

// The design's line is about 1.7 u for an average voice; slice one aims at 1.3 u or less for every preset. Shed rung 0 thins SUPERSAW and
// the PWM ensemble, rung 1 swaps the ladder for the SVF; every note still sounds at its pitch.
static void testCostAndShed() {
    for (int p = 0; p < prism::kPresetCount; ++p) {
        enginehost::Lane L(prism::kDesc, prism::kPresets[p].v);
        CHECK_IN(prism::kDesc.cost(L.patch), 0.4, 1.9, "preset cost() units");
    }
    {
        enginehost::Lane k(prism::kDesc, presetValues(prism::kDesc, "HYPER"));
        const float before = prism::kDesc.cost(k.patch);
        prism::kDesc.shed(k.patch, 1);
        CHECK(prism::kDesc.cost(k.patch) < 0.92f * before);   // (a saw costs a sixtieth of a unit: it is a corner now and then in a sum)
        const std::vector<float> x = enginehost::play(k, {{0, 127, 60}}, ms(500));
        CHECK(allClean(x));
        CHECK_IN(lineDb(peakOf(x)), -15, -1, "HYPER after shed rung 0, peak");
    }
    {
        enginehost::Lane k(prism::kDesc, presetValues(prism::kDesc, "SAW BASS"));
        const float before = prism::kDesc.cost(k.patch);
        prism::kDesc.shed(k.patch, 2);
        CHECK(prism::kDesc.cost(k.patch) < before);
        CHECK(allClean(enginehost::play(k, {{0, 127, 60}}, ms(500))));
    }
}

// Every model under every rung, on patches that run all PRISM's options: the note still sounds, near the level it had, and a rung taken or given
// back under a held note puts no step into it (a wrong filter's state, or a stage's old one, reads as a step far over the signal).
static void testShedUnderANote() {
    const int half = 8192;
    for (int model = 0; model < prism::kModelCount; ++model)
        for (int ftype = 0; ftype < prism::kFilterTypes; ++ftype) {
            std::vector<int16_t> v = plain(model);
            v[prism::SHAPE] = 300; v[prism::TIMBRE] = 400; v[prism::MORPH] = 300; v[prism::STACK] = 4; v[prism::STACK_DET] = 200; v[prism::STACK_MIX] = 700;
            v[prism::O2_LEVEL] = 500; v[prism::O2_TUNE] = 120; v[prism::SUB] = 300; v[prism::HI_CUT] = 9500;
            v[prism::BITS] = 10; v[prism::RATE] = 250; v[prism::LOOP_ERR] = 300; v[prism::COMPAND] = 500;
            v[prism::FTYPE] = (int16_t)ftype; v[prism::CUTOFF] = 750; v[prism::RESO] = 600; v[prism::FENV] = 0; v[prism::DRIVE] = 200;
            v[prism::SUSTAIN] = 1000;
            for (int k = 0; k < 4; ++k)
                for (int back = 0; back < 2; ++back) {
                    enginehost::Lane more(prism::kDesc, v.data()), fewer(prism::kDesc, v.data()), L(prism::kDesc, v.data());
                    prism::kDesc.shed(more.patch, (uint16_t)((1 << k) - 1));
                    prism::kDesc.shed(fewer.patch, (uint16_t)((2 << k) - 1));
                    CHECK(prism::kDesc.cost(fewer.patch) <= prism::kDesc.cost(more.patch) + 1e-4f);
                    engines::NoteEvent ev{};
                    ev.note = 48; ev.vel = 110; ev.gate = 0xFFFF; ev.ratchet = 1; ev.step = core::kNoStep;
                    std::vector<float> x((size_t)(2 * half), 0.0f);
                    if (back) {   // (the full patch first, so the parts taken have old state to come back to)
                        std::memcpy(L.patch, more.patch, sizeof L.patch);
                        prism::kDesc.start(L.voice, L.patch, ev, L.ctx);
                        std::vector<float> lead(4096, 0.0f);
                        L.render(lead.data(), 4096);
                    }
                    std::memcpy(L.patch, back ? fewer.patch : more.patch, sizeof L.patch);
                    if (!back) prism::kDesc.start(L.voice, L.patch, ev, L.ctx);
                    L.render(x.data(), half - 8);   // the change falls inside a control block, as a hit's offset can make it
                    std::memcpy(L.patch, back ? more.patch : fewer.patch, sizeof L.patch);
                    L.render(x.data() + half - 8, half + 8);
                    CHECK(allClean(x));
                    double a = 0.0, b = 0.0;
                    float peak = 0.0f, at = 0.0f;
                    for (int i = half / 2; i < half - 8; ++i) { a += x[i] * x[i]; peak = std::fmax(peak, std::fabs(x[i])); }
                    for (int i = half - 8; i < half + 64; ++i) at = std::fmax(at, std::fabs(x[i]));
                    for (int i = half + half / 2; i < 2 * half; ++i) { b += x[i] * x[i]; peak = std::fmax(peak, std::fabs(x[i])); }
                    a /= half / 2 - 8; b /= half / 2;
                    const std::string what = std::string(back ? "rung given back " : "rung taken ") + std::to_string(k) + ", model " + std::to_string(model) + ", filter " + std::to_string(ftype);
                    CHECK_IN(10.0 * std::log10(b / a), -9.0, 9.0, (what + ": level change, dB").c_str());
                    CHECK_IN(at / peak, 0.0, 1.6, (what + ": peak at the change over the note's").c_str());
                }
        }
}

static void testIdList() {
    std::vector<IdRow> r;
    for (int i = 0; i < prism::kDesc.nParams; ++i) {
        std::string name = prism::kDesc.params[i].name;
        for (char& ch : name) if (ch == ' ') ch = '_';
        r.push_back({"prism." + std::to_string(i), name});
    }
    const std::string e = checkIdList(here() + "/../core/ids/prism.ids", r);
    if (!e.empty()) std::printf("FAIL %s\n", e.c_str());
    CHECK(e.empty());
}

// The OSC 2 face: VA's second oscillator at its own interval and shape, the sub's octave, the low cut.
static void testOsc2() {
    std::vector<int16_t> v = plain(prism::kVa);
    v[prism::SHAPE] = 0; v[prism::TIMBRE] = 0; v[prism::MORPH] = 0;           // a triangle alone: its own peak is the fundamental
    v[prism::O2_LEVEL] = 1000; v[prism::O2_SHAPE] = 0; v[prism::O2_TUNE] = 70; // a second triangle a fifth up
    const double f0 = tunedHz(v.data());
    enginehost::Lane L(prism::kDesc, v.data());
    const std::vector<float> x = enginehost::play(L, {{0, 127, 60}}, ms(500));
    CHECK_IN(std::fabs(cents(strongestHz(x, ms(500), f0 * 1.3, f0 * 1.7), f0 * 1.4983)), 0, 15, "O2 TUNE +7: a fifth up");
    CHECK_IN(std::fabs(cents(strongestHz(x, ms(500), f0 * 0.8, f0 * 1.2), f0)), 0, 15, "the first oscillator stays");
    // beside another model (FOLD's sine): the added VA oscillator a fifth up
    std::vector<int16_t> fv = plain(prism::kFold);
    fv[prism::SHAPE] = 0; fv[prism::TIMBRE] = 0; fv[prism::MORPH] = 0;
    fv[prism::O2_LEVEL] = 1000; fv[prism::O2_SHAPE] = 0; fv[prism::O2_TUNE] = 70;
    enginehost::Lane F(prism::kDesc, fv.data());
    CHECK_IN(std::fabs(cents(strongestHz(enginehost::play(F, {{0, 127, 60}}, ms(500)), ms(500), f0 * 1.3, f0 * 1.7), f0 * 1.4983)), 0, 15,
             "O2 beside FOLD: a fifth up");
    // SUB OCT 1: two octaves under the oscillator
    std::vector<int16_t> s = plain(prism::kVa);
    s[prism::SHAPE] = 0; s[prism::TIMBRE] = 0; s[prism::MORPH] = 0; s[prism::SUB] = 1000; s[prism::SUB_OCT] = 1;
    enginehost::Lane S(prism::kDesc, s.data());
    CHECK_IN(std::fabs(cents(strongestHz(enginehost::play(S, {{0, 127, 60}}, ms(500)), ms(500), f0 * 0.15, f0 * 0.35), f0 * 0.25)), 0, 15,
             "SUB OCT 1: two octaves under");
    // O2 SHAPE -1000: a pure sine an octave up beside ADDITIVE's lone fundamental: nothing at the third harmonic
    std::vector<int16_t> o = plain(prism::kAdditive);
    o[prism::SHAPE] = 0; o[prism::O2_LEVEL] = 500; o[prism::O2_SHAPE] = -1000; o[prism::O2_TUNE] = 120;
    enginehost::Lane O(prism::kDesc, o.data());
    const std::vector<float> xo = enginehost::play(O, {{0, 127, 60}}, ms(500));
    const Spectrum spo = spectrum(xo, ms(500));
    auto atO = [&](double hz) { return spo.mag[(size_t)std::lround(hz / spo.hzPerBin)]; };
    CHECK_IN(20.0 * std::log10(atO(2 * f0) / atO(f0)), -12.0, 0.0, "O2 sine an octave up: its level, dB");
    CHECK_IN(20.0 * std::log10(atO(3 * f0) / atO(f0)), -200.0, -50.0, "O2 sine: no third harmonic, dB");
    // OSC 2's level is CATHODE's sum: at O2 LEVEL 1000 as loud as ADDITIVE's lone partial (0.8), and at full level beside WAVETABLE
    auto fifth = [&](int model) {   // the O2 sine a fifth up, and the lead's fundamental, dB
        std::vector<int16_t> p = plain(model);
        p[prism::SHAPE] = 0; p[prism::O2_LEVEL] = 1000; p[prism::O2_SHAPE] = -1000; p[prism::O2_TUNE] = 70;
        enginehost::Lane L(prism::kDesc, p.data());
        const Spectrum sp = spectrum(enginehost::play(L, {{0, 127, 60}}, ms(500)), ms(500));
        auto near = [&](double hz) { const size_t k = (size_t)std::lround(hz / sp.hzPerBin); return 20.0 * std::log10(std::max({sp.mag[k - 1], sp.mag[k], sp.mag[k + 1]})); };
        return std::make_pair(near(f0 * std::pow(2.0, 7.0 / 12.0)), near(f0));
    };
    const auto add = fifth(prism::kAdditive), tab = fifth(prism::kWavetable);
    CHECK_IN(add.first - add.second, -0.7, 0.7, "O2 LEVEL 1000 beside ADDITIVE: level with its partial, dB");
    CHECK_IN(tab.first - add.first, 1.4, 2.5, "O2 LEVEL 1000 beside WAVETABLE: at 1, against 0.8 beside ADDITIVE, dB");
    // LOW CUT 1000 Hz: the fundamental of a low saw drops by far more than its tenth harmonic
    std::vector<int16_t> c = plain(prism::kVa);
    c[prism::TUNE] = 360; c[prism::SHAPE] = 333; c[prism::TIMBRE] = 0; c[prism::MORPH] = 0;
    enginehost::Lane A(prism::kDesc, c.data());
    const std::vector<float> open = enginehost::play(A, {{0, 127, 60}}, ms(500));
    c[prism::LOW_CUT] = 1000;
    enginehost::Lane B(prism::kDesc, c.data());
    const std::vector<float> cut = enginehost::play(B, {{0, 127, 60}}, ms(500));
    const double fl = tunedHz(c.data());
    const Spectrum so = spectrum(open, ms(500)), sc = spectrum(cut, ms(500));
    auto at = [](const Spectrum& sp, double hz) { return sp.mag[(size_t)std::lround(hz / sp.hzPerBin)]; };
    const double dropLow = 20.0 * std::log10(at(sc, fl) / at(so, fl)), dropHigh = 20.0 * std::log10(at(sc, 20 * fl) / at(so, 20 * fl));
    CHECK_IN(dropLow, -80.0, -20.0, "LOW CUT: the fundamental of a 65 Hz saw, dB");
    CHECK_IN(dropHigh, -3.0, 1.0, "LOW CUT: its twentieth harmonic, dB");
    // it takes the oscillators and the sub, not the noise (CATHODE's HPF): with the oscillators off it changes nothing
    std::vector<int16_t> n = plain(prism::kVa);
    n[prism::OSC_LEVEL] = -600; n[prism::NOISE] = 1000; n[prism::SUB] = 0;
    enginehost::Lane N0(prism::kDesc, n.data());
    const std::vector<float> hiss = enginehost::play(N0, {{0, 127, 60}}, ms(200));
    n[prism::LOW_CUT] = 1000;
    enginehost::Lane N1(prism::kDesc, n.data());
    CHECK(hiss == enginehost::play(N1, {{0, 127, 60}}, ms(200)));
    double heard = 0; for (float q : hiss) heard += (double)q * q;
    CHECK(heard > 1e-4);
    // HI CUT 10 kHz: an open saw keeps its third harmonic and loses the one nearest 15 kHz
    std::vector<int16_t> hc = plain(prism::kVa);
    hc[prism::CUTOFF] = 1000; hc[prism::TUNE] = 750;   // 622 Hz
    enginehost::Lane H0(prism::kDesc, hc.data());
    const Spectrum h0 = spectrum(enginehost::play(H0, {{0, 127, 60}}, ms(300)), ms(300));
    hc[prism::HI_CUT] = 10000;
    enginehost::Lane H1(prism::kDesc, hc.data());
    const Spectrum h1 = spectrum(enginehost::play(H1, {{0, 127, 60}}, ms(300)), ms(300));
    const double fh = tunedHz(hc.data());
    CHECK_IN(20.0 * std::log10(at(h1, 3 * fh) / at(h0, 3 * fh)), -1.0, 0.5, "HI CUT: the third harmonic, dB");
    const double top = std::round(15000.0 / fh) * fh;
    CHECK_IN(20.0 * std::log10(at(h1, top) / at(h0, top)), -200.0, -30.0, "HI CUT: the harmonic nearest 15 kHz, dB");
}

// Phase 2 of the CATHODE superset: the RC attack, the free-running LFO and the converter (GRIT).
static void testCharacter() {
    auto rmsAt = [](const std::vector<float>& x, int at, int n) {
        double a = 0; for (int i = at; i < at + n; ++i) a += (double)x[(size_t)i] * x[(size_t)i];
        return std::sqrt(a / n);
    };
    // ATK CURVE RC: a quarter into a 400 ms attack the charge is well past the line's quarter, and both arrive together
    std::vector<int16_t> v = plain(prism::kVa);
    v[prism::ATTACK] = 400;
    enginehost::Lane lin(prism::kDesc, v.data());
    const std::vector<float> xl = enginehost::play(lin, {{0, 127, 60}}, ms(600));
    v[prism::ATK_CURVE] = 1;
    enginehost::Lane rc(prism::kDesc, v.data());
    const std::vector<float> xr = enginehost::play(rc, {{0, 127, 60}}, ms(600));
    const double ql = rmsAt(xl, ms(95), ms(10)), qr = rmsAt(xr, ms(95), ms(10)), el = rmsAt(xl, ms(450), ms(50)), er = rmsAt(xr, ms(450), ms(50));
    CHECK_IN(qr / ql, 1.4, 2.0, "ATK CURVE RC: level a quarter into the attack over the line's");
    CHECK_IN(er / el, 0.97, 1.03, "ATK CURVE RC: the same level once the attack is done");
    // LFO FREE: the phase comes from the lane's clock, so the same hit at another time sounds different; OFF restarts it
    for (int on = 0; on < 2; ++on) {
        std::vector<int16_t> f = plain(prism::kVa);
        f[prism::LFO_DEPTH] = 600; f[prism::LFO_RATE] = 300; f[prism::LFO_DEST] = prism::kToPitch; f[prism::LFO_FREE] = (int16_t)on;
        enginehost::Lane A(prism::kDesc, f.data()), B(prism::kDesc, f.data());
        B.mod.t = 7000;   // a sixth of the LFO's 3 Hz cycle later
        const std::vector<float> xa = enginehost::play(A, {{0, 127, 60}}, ms(200)), xb = enginehost::play(B, {{0, 127, 60}}, ms(200));
        double d = 0; for (size_t i = 0; i < xa.size(); ++i) d = std::fmax(d, std::fabs((double)xa[i] - xb[i]));
        if (on) CHECK_IN(d, 0.05, 10.0, "LFO FREE ON: a later hit starts at another phase");
        else CHECK_IN(d, 0.0, 1e-6, "LFO FREE OFF: every hit restarts the LFO");
    }
    // GRIT: RATE 20 (2 kHz) holds a sine at 262 Hz, so its image at 2000 - f0 appears; BITS 1 squares it into odd harmonics
    std::vector<int16_t> g = plain(prism::kFold);
    g[prism::SHAPE] = 0; g[prism::TIMBRE] = 0; g[prism::MORPH] = 0;
    const double f0 = tunedHz(g.data());
    enginehost::Lane G0(prism::kDesc, g.data());
    const Spectrum s0 = spectrum(enginehost::play(G0, {{0, 127, 60}}, ms(500)), ms(500));
    g[prism::RATE] = 20;
    enginehost::Lane G1(prism::kDesc, g.data());
    const std::vector<float> held = enginehost::play(G1, {{0, 127, 60}}, ms(500));
    const Spectrum s1 = spectrum(held, ms(500));
    auto at = [](const Spectrum& sp, double hz) { return sp.mag[(size_t)std::lround(hz / sp.hzPerBin)]; };
    CHECK_IN(20.0 * std::log10(at(s1, 2000.0 - f0) / at(s0, 2000.0 - f0)), 20.0, 200.0, "RATE 2 kHz: the image at 2000 - f0 rises, dB");
    CHECK_IN(std::fabs(cents(strongestHz(held, ms(500), f0 * 0.8, f0 * 1.2), f0)), 0, 15, "RATE 2 kHz: the note stays");
    g[prism::RATE] = 441; g[prism::BITS] = 1;
    enginehost::Lane G2(prism::kDesc, g.data());
    const Spectrum s2 = spectrum(enginehost::play(G2, {{0, 127, 60}}, ms(500)), ms(500));
    auto upper = [&](const Spectrum& sp) { double a = 0; for (int h = 5; h < 16; h += 2) a += at(sp, h * f0) * at(sp, h * f0); return a; };
    CHECK_IN(10.0 * std::log10(upper(s2) / upper(s0)), 10.0, 200.0, "BITS 1: the odd harmonics from the fifth up rise, dB");
    g[prism::GRIT_MIX] = 0;
    enginehost::Lane G3(prism::kDesc, g.data());
    const Spectrum s3 = spectrum(enginehost::play(G3, {{0, 127, 60}}, ms(500)), ms(500));
    CHECK_IN(std::fabs(10.0 * std::log10(upper(s3) / upper(s0))), 0.0, 0.5, "GRIT MIX 0: the converter is off, dB");
    // ACID (CATHODE's three-pole ladder, saturated feedback): full resonance on a loud saw stays bounded and rings near its own cutoff
    std::vector<int16_t> a = plain(prism::kVa);
    a[prism::FTYPE] = prism::kAcid; a[prism::RESO] = 1000; a[prism::CUTOFF] = 500; a[prism::TUNE] = 360;
    enginehost::Lane AC(prism::kDesc, a.data());
    const std::vector<float> xa = enginehost::play(AC, {{0, 127, 60}}, ms(500));
    double pk = 0; for (float y : xa) pk = std::fmax(pk, std::fabs((double)y));
    CHECK_IN(pk, 0.05, 1.0, "ACID at full resonance: peak");
    // CLASSIC (CATHODE's stage-clipped ladder) at full resonance: bounded too
    std::vector<int16_t> cl = a; cl[prism::FTYPE] = prism::kClassic;
    enginehost::Lane CL(prism::kDesc, cl.data());
    double pc = 0; for (float y : enginehost::play(CL, {{0, 127, 60}}, ms(500))) pc = std::fmax(pc, std::fabs((double)y));
    CHECK_IN(pc, 0.05, 1.0, "CLASSIC at full resonance: peak");
    const double fcHz = std::pow(2.0, 4.321928 + 9.965784 * 0.5) * 0.57735;
    CHECK_IN(std::fabs(cents(strongestHz(xa, ms(500), fcHz * 0.7, fcHz * 1.4), fcHz)), 0, 400, "ACID rings within a third of its cutoff");
}

// BANK: WAVETABLE reads a card bank through its Ref (audio/WaveBanks.h). A bank of pure third harmonics puts the note's energy there; when
// the main loop lets the slot go, the next render plays the built-in tables; with no store, BANK changes nothing.
struct MemNpk : storage::NpkSource {
    std::vector<uint8_t> b;
    uint32_t size() override { return (uint32_t)b.size(); }
    bool readAt(uint32_t at, void* dst, uint32_t n) override {
        if (at > b.size() || n > b.size() - at) return false;
        std::memcpy(dst, b.data() + at, n);
        return true;
    }
};
static void testBank() {
    using audio::WaveBanks;
    using namespace storage;
    const int id = 5;
    const uint32_t table = kNpkHeader + kNpkEntry;
    MemNpk m;
    m.b.assign(table + WaveBanks::kSectionBytes, 0);
    std::memcpy(m.b.data(), "NPK1", 4);
    npkWr16(m.b.data() + 4, 1); npkWr16(m.b.data() + 6, 1); npkWr32(m.b.data() + 8, (uint32_t)m.b.size());
    uint8_t* e = m.b.data() + kNpkHeader;
    std::memcpy(e, "BANK", 4); npkWr32(e + 4, table); npkWr32(e + 8, WaveBanks::kSectionBytes);
    uint8_t* h = m.b.data() + table;
    npkWr16(h, id); h[2] = WaveBanks::kFrames; npkWr16(h + 4, WaveBanks::kLen);
    const double A = 16000.0, kPi = 3.14159265358979;
    const float un = (float)(1.0 / (6.0 * kPi * A));   // the integral of sin(2 pi 3 x) is (1 - cos) / (6 pi)
    uint32_t ub; std::memcpy(&ub, &un, 4); npkWr32(h + 8, ub);
    uint8_t* q = h + WaveBanks::kHeadBytes;
    for (int f = 0; f < WaveBanks::kFrames; ++f)
        for (int k = 0; k < WaveBanks::kStride; ++k)
            npkWr16(q + 2 * (f * WaveBanks::kStride + k), (uint32_t)(int16_t)std::lround(A * (1.0 - std::cos(2.0 * kPi * 3.0 * k / WaveBanks::kLen))));
    npkWr32(h + 12, ~npkCrcUpdate(0xFFFFFFFFu, q, WaveBanks::kSampleBytes));
    npkWr32(m.b.data() + 12, ~npkCrcUpdate(0xFFFFFFFFu, m.b.data() + 16, m.b.size() - 16));
    WaveBanks& w = *new WaveBanks;
    const int16_t ids[] = {id};
    CHECK(w.attach(&m) == 1);
    for (int i = 0; i < 8 && !w.want(ids, 1); ++i) {}
    CHECK(w.resident(id));

    std::vector<int16_t> v = plain(prism::kWavetable);
    v[prism::SHAPE] = 0; v[prism::TIMBRE] = 0; v[prism::MORPH] = 0;   // the built-in GLASS bank's sine frame
    v[prism::BANK] = id;
    const double f0 = tunedHz(v.data());
    enginehost::Lane L(prism::kDesc, v.data());
    L.ctx.banks = &w;
    L.d.compile(v.data(), L.ctx, L.patch);
    const std::vector<float> x = enginehost::play(L, {{0, 127, 60}}, ms(300));
    const Spectrum sp = spectrum(x, ms(300));
    auto at = [&](const Spectrum& s, double hz) { return s.mag[(size_t)std::lround(hz / s.hzPerBin)]; };
    CHECK_IN(20.0 * std::log10(at(sp, 3 * f0) / at(sp, f0)), 30.0, 300.0, "BANK: the card's third-harmonic bank over the fundamental, dB");
    double pk = 0; for (float y : x) pk = std::fmax(pk, std::fabs((double)y));
    CHECK_IN(pk, 0.05, 1.5, "BANK: the card bank's level");
    {   // O2 BANK: OSC 2 an octave up reads the card's third-harmonic bank beside the built-in sine frame (CATHODE's bank + bank)
        std::vector<int16_t> o = v;
        o[prism::BANK] = -1; o[prism::O2_LEVEL] = 1000; o[prism::O2_TUNE] = 120; o[prism::O2_SHAPE] = 0; o[prism::O2_BANK] = id;
        enginehost::Lane O(prism::kDesc, o.data());
        O.ctx.banks = &w;
        O.d.compile(o.data(), O.ctx, O.patch);
        const Spectrum so = spectrum(enginehost::play(O, {{0, 127, 60}}, ms(300)), ms(300));
        CHECK_IN(20.0 * std::log10(at(so, 6 * f0) / at(so, 2 * f0)), 20.0, 300.0, "O2 BANK: OSC 2 plays the card bank (its third harmonic over its fundamental), dB");
        CHECK_IN(20.0 * std::log10(at(so, 6 * f0) / at(so, f0)), -12.0, 12.0, "O2 BANK: OSC 2 at full level beside the main frame, dB");
    }
    w.attach(nullptr);   // the main loop lets every slot go: the Ref is dead
    std::vector<float> y((size_t)ms(300), 0.0f);
    L.render(y.data(), ms(300));
    const Spectrum sb = spectrum(y, ms(300));
    CHECK_IN(20.0 * std::log10(at(sb, f0) / at(sb, 3 * f0)), 0.0, 300.0, "BANK let go: the built-in frame's fundamental leads again, dB");
    // no store (the web's first boot, a host test): BANK is the built-in tables, bit for bit
    std::vector<int16_t> b = v;
    b[prism::BANK] = -1;
    enginehost::Lane B0(prism::kDesc, b.data()), B1(prism::kDesc, v.data());
    const std::vector<float> x0 = enginehost::play(B0, {{0, 127, 60}}, ms(100)), x1 = enginehost::play(B1, {{0, 127, 60}}, ms(100));
    CHECK(x0 == x1);
    delete &w;
}

// GRIT (engines/PrismGrit.h): CATHODE's COMPAND, DRIFT, LOOP ERR and WOW, measured against lean's maths (tests/ref/src/lean/LeanPart.cpp).
static void testGrit() {
    using namespace prism::grit;
    const float sr = 48000.0f;
    // COMPAND: the converter against lean's libm mu-law (logf / expm1f, roundf), on a decaying sine at full rate
    for (int bits : {8, 16}) {
        Coef c; compile(c, bits == 16 ? 0 : bits, 0, 1.0f, 1.0f, 0, 0, 0, sr);
        State st; start(st, 1, sr);
        const float mu = 255.0f, lmu = logf(1.0f + mu), lh = std::pow(2.0f, (float)bits - 1.0f);
        double err = 0, sig = 0; int flips = 0;
        for (int blk = 0; blk < 300; ++blk) {
            float buf[16], ref[16];
            for (int j = 0; j < 16; ++j) {
                const int i = blk * 16 + j;
                buf[j] = 0.9f * std::exp(-i / 2000.0f) * std::sin(0.031f * (float)i);
                const float x = buf[j], a = logf(1.0f + mu * fabsf(x)) / lmu;
                const float q = roundf((x < 0 ? -a : a) * lh) / lh;
                ref[j] = (q < 0 ? -1.0f : 1.0f) * expm1f(fabsf(q) * lmu) / mu;
                sig += (double)ref[j] * ref[j];
            }
            block(st, c, buf, 16);
            for (int j = 0; j < 16; ++j) { const double d = buf[j] - ref[j]; err += d * d; if (fabs(d) > 1e-6) ++flips; }
        }
        CHECK_IN(10.0 * std::log10(sig / (err + 1e-30)), bits == 8 ? 40.0 : 90.0, 400.0, "COMPAND vs lean's libm mu-law, dB signal over the difference");
        CHECK_IN((double)flips / 4800.0, 0.0, 0.02, "COMPAND: share of samples a quantiser step off lean's");
    }
    // DRIFT and WOW: lean's wander, sample for sample (the same SlowNoise draws and formula), seeded per hit
    {
        Coef c; compile(c, 0, 0, 1.0f, 0, 1.0f, 0, 1.0f, sr);
        State a, b, o; start(a, 7, sr); start(b, 7, sr); start(o, 8, sr);
        lean::SlowNoise w, f, l;
        const uint32_t sd = 0x13579BDFu + 7u * 2654435761u;
        w.seed(sd, (int)(sr / 2.7f)); f.seed(sd ^ 0x9E3779B9u, (int)(sr / 11.0f)); l.seed(sd + 0x6D2B79F5u, (int)(sr / 1.3f));
        float prev = 0.7f * w.at() + 0.3f * f.at(), worst = 0, lo = 1e9f, hi = -1e9f, apart = 0;
        for (int k = 0; k < 3000; ++k) {   // one second of control blocks
            const float st = control(a, c, 16, sr);
            const float wn = w.advance(16), mp = 0.7f * wn + 0.3f * f.advance(16);
            const float ref = 0.8f * wn + 17.312340f * (-(0.0012f * sr) * (mp - prev) / 16.0f);
            prev = mp; l.advance(16);
            worst = fmaxf(worst, fabsf(st - ref));
            lo = fminf(lo, st); hi = fmaxf(hi, st);
            CHECK(control(b, c, 16, sr) == st);
            apart = fmaxf(apart, fabsf(control(o, c, 16, sr) - st));
        }
        CHECK_IN(worst, 0.0, 1e-5, "DRIFT and WOW: semitones off lean's");
        CHECK_IN(hi - lo, 0.2, 3.0, "DRIFT and WOW at 1000: the pitch's swing over a second, semitones");
        CHECK_IN(apart, 0.05, 10.0, "another hit wanders another way, semitones apart at most");
        Coef none; compile(none, 0, 0, 1.0f, 0, 0, 0, 0, sr);
        CHECK(!none.on && control(a, none, 16, sr) == 0.0f);
    }
    // LOOP ERR: lean's seam on a sine at the note (one cycle a 48 samples): the same output
    {
        Coef c; compile(c, 0, 0, 1.0f, 0, 0, 1.0f, 0, sr);
        State st; start(st, 1, sr); st.cyc = 1.0f / 48.0f;
        float seam = 0, prev = 0, worst = 0;
        for (int blk = 0; blk < 100; ++blk) {
            float buf[16];
            for (int j = 0; j < 16; ++j) buf[j] = std::sin(6.2831853f * (float)(blk * 16 + j) / 48.0f);
            float ref[16];
            for (int j = 0; j < 16; ++j) { const float x = buf[j]; ref[j] = x + seam * (prev - x); prev = x; seam += 1.0f / 48.0f; if (seam >= 1.0f) seam -= 1.0f; }
            block(st, c, buf, 16);
            for (int j = 0; j < 16; ++j) worst = fmaxf(worst, fabsf(buf[j] - ref[j]));
        }
        CHECK_IN(worst, 0.0, 1e-6, "LOOP ERR vs lean's seam");
    }
    // In the engine: GRIT MIX 0 turns every one of them off (bit-identical), and each changes the sound when on
    auto run = [](int param, int value, int mix) {
        std::vector<int16_t> v = plain(prism::kVa);
        v[prism::GRIT_MIX] = (int16_t)mix; v[(size_t)param] = (int16_t)value;
        enginehost::Lane L(prism::kDesc, v.data());
        return enginehost::play(L, {{0, 127, 60}}, ms(400));
    };
    const std::vector<float> dry = run(prism::COMPAND, 0, 1000);
    for (int p : {(int)prism::COMPAND, (int)prism::DRIFT, (int)prism::LOOP_ERR, (int)prism::WOW}) {
        CHECK(run(p, 1000, 0) == dry);
        const std::vector<float> wet = run(p, 1000, 1000);
        double d = 0, e = 0;
        for (size_t i = 0; i < dry.size(); ++i) { d += (wet[i] - dry[i]) * (wet[i] - dry[i]); e += dry[i] * dry[i]; }
        CHECK_IN(10.0 * std::log10(e / (d + 1e-30)), -10.0, p == prism::COMPAND ? 100.0 : 60.0, prism::kDesc.params[p].name);   // COMPAND alone: 16 bits, near transparent (as lean's)
    }
    // WOW moves the pitch: the strongest peak over a late window sits within a semitone of the note, and is not exactly the dry one
    const double f0 = tunedHz(plain(prism::kVa).data());
    const std::vector<float> wow = run(prism::WOW, 1000, 1000);
    std::vector<float> late(wow.begin() + ms(200), wow.end());
    CHECK_IN(std::fabs(cents(strongestHz(late, (int)late.size(), f0 * 0.8, f0 * 1.25), f0)), 0.0, 100.0, "WOW: cents off the note");

    // A note struck with GRIT off, then DRIFT and WOW turned up under it: the wanders have a clock (they once had none, and never came back)
    std::vector<int16_t> v = plain(prism::kVa);
    v[prism::GRIT_MIX] = 1000;
    enginehost::Lane L(prism::kDesc, v.data());
    strikeEv(L, 127, 60, 0xFFFF);
    std::vector<float> x((size_t)ms(100));
    L.render(x.data(), (int)x.size());
    v[prism::DRIFT] = v[prism::WOW] = 1000;
    L.d.compile(v.data(), L.ctx, L.patch);
    L.render(x.data(), (int)x.size());
    bool finite = true;
    for (float s : x) finite = finite && std::isfinite(s);
    CHECK(finite);
}

// MODEL turned (or a card, or a load) under a sounding note, in the middle of a control block: what the voice worked out for one model is never read as
// another's. Every pair of models, bounded by full scale and a little (found by tests/play/test_long_play.cpp: a wavetable read through no table at all).
static void testModelUnderANote() {
    for (int from = 0; from < prism::kModelCount; ++from)
        for (int to = 0; to < prism::kModelCount; ++to) {
            if (from == to) continue;
            enginehost::Lane L(prism::kDesc, plain(from).data());
            strikeEv(L, 127, 60, 0);
            std::vector<float> x(840, 0.0f);
            L.render(x.data(), 328);   // half way into a control block
            prism::kDesc.compile(plain(to).data(), L.ctx, L.patch);
            L.render(x.data() + 328, 512);
            CHECK(allClean(x) && peakOf(x) < 2.5f);
        }
}

// Where the host cuts a block changes nothing in a note: a control block is rendered whole and handed out in pieces (Voice::body).
static void testCuts() {
    for (int model = 0; model < prism::kModelCount; ++model)
        for (int rich = 0; rich < 2; ++rich) {
            std::vector<int16_t> v = plain(model);
            v[prism::MORPH] = 400;
            if (rich) { v[prism::SUB] = 400; v[prism::NOISE] = 200; v[prism::DRIVE] = 300; v[prism::O2_LEVEL] = 500; v[prism::RING] = 500; v[prism::LFO_DEPTH] = 300; }   // (not CLIP: its slope over a tiny step magnifies the envelope's last bit)
            const auto play = [&](bool cut) {
                enginehost::Lane L(prism::kDesc, v.data());
                strikeEv(L, 110, 52, 0xffff);
                std::vector<float> x(4096, 0.0f);
                uint32_t dice = 7;
                for (int i = 0; i < (int)x.size();) {
                    dice = dice * 1664525u + 1013904223u;
                    const int n = std::min((int)x.size() - i, cut ? 1 + (int)(dice >> 27) : enginehost::kSeg);
                    L.render(x.data() + i, n);
                    i += n;
                }
                return x;
            };
            const std::vector<float> a = play(false), b = play(true);
            double off = 0;
            for (size_t i = 0; i < a.size(); ++i) off = std::fmax(off, std::fabs((double)a[i] - b[i]));
            CHECK_IN(off, 0, 2e-6, "a cut moves the note by no more than its envelope's rounding");
        }
}

// ADDITIVE works a low note out every second or fourth sample and runs ahead by a few: a bend that jumps over a limit lands without a click.
static void testAdditiveJump() {
    std::vector<int16_t> v = plain(prism::kAdditive);
    v[prism::SHAPE] = 300; v[prism::TIMBRE] = 700; v[prism::CUTOFF] = 1000;
    enginehost::Lane L(prism::kDesc, v.data());
    strikeEv(L, 110, 60, 0xffff);
    std::vector<float> x(32000, 0.0f);
    for (int i = 0; i < (int)x.size(); i += 32) {
        L.mod.bend = (i / 1600) & 1 ? 1.0f : 0.0f;   // an octave, 20 times a second
        L.render(x.data() + i, 32);
    }
    float step = 0;
    for (size_t i = 200; i < x.size(); ++i) step = std::fmax(step, std::fabs(x[i] - x[i - 1]));
    CHECK_IN(step / peakOf(x), 0, 0.45, "ADDITIVE, the largest step under a bend that jumps, over the peak");
}

int main() {
    const char* u = std::getenv("DBOY_UPDATE_GOLDEN");
    const bool update = u && *u && *u != '0';
    testRegistry();
    testDescriptor();
    testIdList();
    std::printf("PRISM presets (velocity 127, COLOUR neutral):\n");
    for (const Bound& b : kBounds) testPreset(b, update);
    testTuning();
    testBandLimit();
    testMacros();
    testListens();
    testGate();
    testChord();
    testCostAndShed();
    testShedUnderANote();
    testModelUnderANote();
    testCuts();
    testAdditiveJump();
    testOsc2();
    testCharacter();
    testBank();
    testStack();
    testTableStack();
    testLfoShapes();
    testGain();
    testO2Fine();
    testOscLevel();
    testRing();
    testSubTune();
    testSubInv();
    testFilter2();
    testGrit();
    std::printf("prism: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
