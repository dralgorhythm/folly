// Host tests for the Drum engine and the COLOUR stage (firmware/src/engines). The sound bounds are the demo deputy's, committed before the
// kernel (research/kernel-bounds.md, "Drum engine (S10)"); the render goldens may only be pinned inside them.
//   tests/build/engines/drum_test                          check
//   DBOY_UPDATE_GOLDEN=1 tests/build/engines/drum_test     rewrite tests/engines/golden/*.wav (a change that MEANS to change the sound:
//                                                          add a line to the change manifest)
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../core/IdList.h"
#include "EngineHost.h"
#include "engines/Colour.h"
#include "engines/Drum.h"
#include "core/Registry.h"
#include "engines/Registry.h"

using namespace engines;
using enginehost::kSr;

static int gFail = 0, gChecks = 0;
#define CHECK(cond)                                                                                   \
    do {                                                                                              \
        ++gChecks;                                                                                    \
        if (!(cond)) { ++gFail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); }       \
    } while (0)
#define CHECK_IN(x, lo, hi, what)                                                                                         \
    do {                                                                                                                  \
        ++gChecks;                                                                                                        \
        const double v_ = (x);                                                                                            \
        if (!(v_ >= (lo) && v_ <= (hi))) { ++gFail; std::printf("FAIL %s:%d  %s = %g, bound [%g, %g]\n", __FILE__, __LINE__, what, v_, (double)(lo), (double)(hi)); } \
    } while (0)

// Files next to this source (the folder glob in tests/CMakeLists.txt passes no paths).
static std::string here() {
    std::string f = __FILE__;
    const size_t k = f.find_last_of('/');
    return k == std::string::npos ? std::string(".") : f.substr(0, k);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Measures
static int ms(double t) { return (int)std::lround(t * 0.001 * kSr); }
static double dbfs(double a) { return 20.0 * std::log10(a > 1e-12 ? a : 1e-12); }
static double peakOf(const std::vector<float>& x, int* at = nullptr) {
    double p = 0; int ai = 0;
    for (size_t i = 0; i < x.size(); ++i) if (std::fabs(x[i]) > p) { p = std::fabs(x[i]); ai = (int)i; }
    if (at) *at = ai;
    return p;
}
static double maxJump(const std::vector<float>& x, int from, int to) {
    double j = 0;
    for (int i = from < 1 ? 1 : from; i < to && i < (int)x.size(); ++i) j = std::fmax(j, std::fabs((double)x[i] - x[i - 1]));
    return j;
}
// Seconds until the last sample at or above 1e-3 of the peak (-60 dB).
static double decay60(const std::vector<float>& x) {
    const double thr = 1e-3 * peakOf(x);
    int last = 0;
    for (size_t i = 0; i < x.size(); ++i) if (std::fabs(x[i]) >= thr) last = (int)i;
    return last / (double)kSr;
}
static void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * M_PI / (double)len;
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1);
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
struct Spectrum { std::vector<double> mag; double hzPerBin; };
// The window keeps the attack whole and fades the last quarter out (a cosine taper): cutting a hit that still sounds at the window's end
// would add a broadband edge that is in the measurement, not in the sound.
static Spectrum spectrum(const std::vector<float>& x, int n) {
    size_t N = 1;
    while (N < (size_t)n) N <<= 1;
    std::vector<std::complex<double>> a(N);
    const int fade = n / 4;
    for (int i = 0; i < n && i < (int)x.size(); ++i) {
        const int k = i - (n - fade);
        const double w = k < 0 ? 1.0 : 0.5 * (1.0 + std::cos(M_PI * (double)k / (double)fade));
        a[(size_t)i] = w * x[(size_t)i];
    }
    fft(a);
    Spectrum s{std::vector<double>(N / 2), kSr / (double)N};
    for (size_t i = 0; i < N / 2; ++i) s.mag[i] = std::abs(a[i]);
    return s;
}
// Spectral centroid over the first `n` samples, weighted by power (energy): where the sound's energy sits. The magnitude-weighted form is
// printed beside it; it is not used as a gate, because the 1/f skirts of any decaying low tone pull it toward Nyquist (a pure 47 Hz kick body
// reads about 300 Hz and a tom about 700 Hz that way).
static double centroid(const std::vector<float>& x, int n, bool byMagnitude = false) {
    const Spectrum s = spectrum(x, n);
    double num = 0, den = 0;
    for (size_t i = 1; i < s.mag.size(); ++i) {
        const double w = byMagnitude ? s.mag[i] : s.mag[i] * s.mag[i];
        num += w * (double)i * s.hzPerBin; den += w;
    }
    return den > 0 ? num / den : 0;
}
// Share of the energy (power) below `lo` Hz and above `hi` Hz.
static void energySplit(const std::vector<float>& x, int n, double lo, double hi, double& below, double& above) {
    const Spectrum s = spectrum(x, n);
    double tot = 0, b = 0, a = 0;
    for (size_t i = 1; i < s.mag.size(); ++i) {
        const double p = s.mag[i] * s.mag[i], f = (double)i * s.hzPerBin;
        tot += p; if (f < lo) b += p; if (f > hi) a += p;
    }
    below = b / tot; above = a / tot;
}
// Frequency from upward zero crossings in [t0, t1) seconds.
static double pitchHz(const std::vector<float>& x, double t0, double t1) {
    const int a = (int)(t0 * kSr), b = (int)(t1 * kSr);
    int first = -1, last = -1, count = 0;
    for (int i = a + 1; i < b && i < (int)x.size(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f) { if (first < 0) first = i; last = i; ++count; }
    return count > 1 ? (count - 1) * (double)kSr / (double)(last - first) : 0.0;
}
// Peaks of the 1 ms envelope in the first `untilMs`: a frame louder than every frame within 3 ms of it and above a quarter of the peak.
static std::vector<double> peaksMs(const std::vector<float>& x, double untilMs) {
    const int fr = ms(1.0), nf = (int)(untilMs + 4);
    std::vector<double> env((size_t)nf, 0.0);
    for (int f = 0; f < nf; ++f)
        for (int i = f * fr; i < (f + 1) * fr && i < (int)x.size(); ++i) env[(size_t)f] = std::fmax(env[(size_t)f], std::fabs(x[(size_t)i]));
    const double top = peakOf(x);
    std::vector<double> out;
    for (int f = 0; f < nf && f <= (int)untilMs; ++f) {
        bool isPeak = env[(size_t)f] > 0.25 * top;
        for (int g = f - 3; g <= f + 3 && isPeak; ++g)
            if (g != f && g >= 0 && g < nf && env[(size_t)g] >= env[(size_t)f]) isPeak = false;
        if (isPeak) out.push_back((double)f);
    }
    return out;
}
static bool allClean(const std::vector<float>& x) {
    for (float v : x) if (!std::isfinite(v) || (v != 0.0f && std::fpclassify(v) == FP_SUBNORMAL)) return false;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Goldens: 16-bit mono WAV, so they can be listened to. Tolerance 1e-3 (contract C3 rule 7: float output is toleranced; FMA alone moves 3e-4).
constexpr double kGoldenTol = 1e-3;
static bool writeWav(const std::string& path, const std::vector<float>& x) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint32_t n = (uint32_t)x.size(), bytes = n * 2, sr = (uint32_t)kSr, br = sr * 2;
    const uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    const uint32_t riff = 36 + bytes, fmtLen = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fmtLen, 4, 1, f);
    std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f); std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f);
    std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
    for (float v : x) { const double c = std::fmax(-1.0, std::fmin(1.0, (double)v)); const int16_t s = (int16_t)std::lround(c * 32767.0); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
    return true;
}
static bool readWav(const std::string& path, std::vector<float>& x) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    unsigned char h[44];
    bool ok = std::fread(h, 1, 44, f) == 44 && std::memcmp(h, "RIFF", 4) == 0 && std::memcmp(h + 36, "data", 4) == 0;
    if (ok) {
        uint32_t bytes; std::memcpy(&bytes, h + 40, 4);
        x.resize(bytes / 2);
        for (float& v : x) { int16_t s = 0; ok = ok && std::fread(&s, 2, 1, f) == 1; v = (float)s / 32767.0f; }
    }
    std::fclose(f);
    return ok;
}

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
// research/kernel-bounds.md, "Drum engine (S10)", as written. Kick "settles at" is read 150 to 300 ms in; the tom's pitch 100 to 250 ms in.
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
    CHECK(fitsCaps(d));
    CHECK(d.nParams == drum::kParams);
    CHECK(d.flags & kOneObject);
    CHECK(d.flags & kMono);
    for (int i = 0; i < d.nParams; ++i) CHECK(d.params[i].lo <= d.params[i].def && d.params[i].def <= d.params[i].hi);
    for (int p = 0; p < d.nPages; ++p)
        for (uint8_t k : d.pages[p].knob) CHECK(k == kNoParam || k < d.nParams);
    CHECK(std::strcmp(d.pages[0].name, "EXCITE") == 0 && std::strcmp(d.pages[1].name, "BODY") == 0);
    for (int i = 0; i < drum::kPresetCount; ++i)
        for (int k = 0; k < d.nParams; ++k) CHECK(d.params[k].lo <= drum::kPresets[i].v[k] && drum::kPresets[i].v[k] <= d.params[k].hi);
    CHECK_IN(drum::kDeclickMs, 1.0, 2.0, "declick ms");   // kernel bounds: the declick lasts 1 to 2 ms
    for (int i = 0; i < colour::kParams; ++i) CHECK(colour::kParamDefs[i].lo <= colour::kParamDefs[i].def && colour::kParamDefs[i].def <= colour::kParamDefs[i].hi);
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
    const drum::Preset* pr = drum::findPreset(b.name);
    CHECK(pr != nullptr);
    if (!pr) return;
    const int16_t* v = pr->v;
    const int n = ms(2000);
    const std::vector<float> x = throughNeutralColour(enginehost::hitOnce(drum::kDesc, v, n));
    const double tail = tailOf(v);

    int at = 0;
    const double peak = dbfs(peakOf(x, &at)), cent = centroid(x, ms(200)), dec = decay60(x);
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

    // Clean: no NaN or denormal, no DC in the tail, idle within 1.5 x the decay.
    CHECK(allClean(x));
    {
        const int a = (int)(dec * 0.5 * kSr), z = (int)(dec * kSr);
        double dc = 0;
        for (int i = a; i < z; ++i) dc += x[(size_t)i];
        dc /= (double)(z - a > 0 ? z - a : 1);
        CHECK_IN(std::fabs(dc), 0, 1e-3, "|DC| over the tail");
        double whole = 0;
        for (int i = 0; i < z; ++i) whole += x[(size_t)i];
        CHECK_IN(std::fabs(whole / (z > 0 ? z : 1)), 0, 1e-3, "|DC| over the whole hit (lanes sum: offsets add up in the mix)");
        enginehost::Lane L(drum::kDesc, v);
        L.strike(127);
        std::vector<float> buf((size_t)ms(3000), 0.0f);
        int idleAt = -1;
        for (int i = 0; i < (int)buf.size(); i += enginehost::kSeg)
            if (!L.render(buf.data() + i, enginehost::kSeg)) { idleAt = i + enginehost::kSeg; break; }
        CHECK(idleAt > 0);
        CHECK_IN(idleAt / (double)kSr, 0, 1.5 * dec, "idle seconds (1.5 x decay)");
    }
    // Same every hit; identical second run; segment sizes do not matter.
    {
        const int gap = (int)(tail * 1.6 * kSr) + 1000;
        enginehost::Lane L(drum::kDesc, v);
        const std::vector<float> two = enginehost::play(L, {{0, 127, 60}, {gap, 127, 60}}, gap * 2);
        double d = 0;
        for (int i = 0; i < gap; ++i) d = std::fmax(d, std::fabs((double)two[(size_t)i] - two[(size_t)(i + gap)]));
        CHECK_IN(d, 0, 1e-4, "difference between two identical hits");
        const std::vector<float> again = enginehost::hitOnce(drum::kDesc, v, n);
        const std::vector<float> bare = enginehost::hitOnce(drum::kDesc, v, n);
        CHECK(std::memcmp(again.data(), bare.data(), bare.size() * sizeof(float)) == 0);
        enginehost::Lane S(drum::kDesc, v);
        const std::vector<float> seg = enginehost::play(S, {{0, 127, 60}}, n, {1, 3, 16, 7, 2, 11, 5, 16, 9});
        CHECK(std::memcmp(seg.data(), bare.data(), bare.size() * sizeof(float)) == 0);
    }
    // Velocity: 64 is 4 to 10 dB under 127, and the level rises with velocity.
    {
        const double p127 = peakOf(enginehost::hitOnce(drum::kDesc, v, ms(300), 127));
        const double p64 = peakOf(enginehost::hitOnce(drum::kDesc, v, ms(300), 64));
        CHECK_IN(dbfs(p127) - dbfs(p64), 4, 10, "dB from velocity 127 to 64");
        double prev = 0;
        bool rising = true;
        for (int vel = 1; vel <= 127; vel += 7) {
            const double p = peakOf(enginehost::hitOnce(drum::kDesc, v, ms(300), (uint8_t)vel));
            rising = rising && p > prev;
            prev = p;
        }
        CHECK(rising);
    }
    // Re-strike: every 16th at 140 BPM, while it still sounds. No jump at a retrigger over 1.5 x the largest inside an undisturbed hit.
    {
        const double clean = maxJump(x, 1, (int)x.size());
        const int step = (int)std::lround(60.0 / 140.0 / 4.0 * kSr);
        std::vector<enginehost::Hit> hits;
        for (int k = 0; k < 8; ++k) hits.push_back({k * step, 127, 60});
        enginehost::Lane L(drum::kDesc, v);
        const std::vector<float> y = enginehost::play(L, hits, step * 9);
        double worst = 0;
        for (int k = 1; k < 8; ++k) worst = std::fmax(worst, maxJump(y, k * step, k * step + ms(drum::kDeclickMs) + enginehost::kSeg));
        CHECK_IN(worst / clean, 0, 1.5, "re-strike jump / clean jump");
        CHECK(allClean(y));
    }
    // DRUM_DUMP=prefix: the raw float render of each preset, for comparing the host's with the WASM build's (tests/engines/CMakeLists.txt)
    if (const char* dump = std::getenv("DRUM_DUMP")) {
        if (FILE* f = std::fopen((std::string(dump) + "_" + b.name + ".f32").c_str(), "wb")) { std::fwrite(x.data(), sizeof(float), x.size(), f); std::fclose(f); }
    }
    // The golden, pinned only once the bounds above hold.
    {
        const int len = (int)std::fmin(ms(500), std::ceil(tail * 1.1 * kSr));   // at most 0.5 s: the golden folder stays under 500 KB
        const std::vector<float> g(x.begin(), x.begin() + len);
        std::string name = b.name;
        for (char& c : name) c = (char)std::tolower((unsigned char)c);
        const std::string path = here() + "/golden/drum_" + name + ".wav";
        if (update) {
            CHECK(writeWav(path, g));
            std::printf("  wrote %s\n", path.c_str());
        } else {
            std::vector<float> ref;
            const bool have = readWav(path, ref);
            CHECK(have);
            CHECK(ref.size() == g.size());
            if (have && ref.size() == g.size()) {
                double d = 0;
                for (size_t i = 0; i < g.size(); ++i) d = std::fmax(d, std::fabs((double)g[i] - ref[i]));
                CHECK_IN(d, 0, kGoldenTol, "max difference from the golden");
            }
        }
    }
}

// The listen points move what they name, and nothing breaks at the ends of their range.
static void testListens() {
    const int16_t* v = drum::findPreset("TOM")->v;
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
    const int16_t* v = drum::findPreset("SNARE")->v;
    enginehost::Lane a(drum::kDesc, v, 0), b(drum::kDesc, v, 1);
    const std::vector<float> x = enginehost::play(a, {{0, 127, 60}}, ms(100)), y = enginehost::play(b, {{0, 127, 60}}, ms(100));
    double d = 0;
    for (size_t i = 0; i < x.size(); ++i) d = std::fmax(d, std::fabs((double)x[i] - y[i]));
    CHECK(d > 0.05);
    enginehost::Lane k(drum::kDesc, drum::findPreset("KICK")->v);
    const float before = drum::kDesc.cost(k.patch);
    drum::kDesc.shed(k.patch, 1);
    CHECK(drum::kDesc.cost(k.patch) < before);
    const std::vector<float> z = enginehost::play(k, {{0, 127, 60}}, ms(300));
    CHECK(allClean(z));
    CHECK(centroid(z, ms(200)) < centroid(enginehost::hitOnce(drum::kDesc, drum::findPreset("KICK")->v, ms(300)), ms(200)));   // the click went
}

static void testColour() {
    const std::vector<float> x = enginehost::hitOnce(drum::kDesc, drum::findPreset("SNARE")->v, ms(400));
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
        // a neutral part has no code in the loop that runs (one loop per combination of parts): with the others on, it changes no sample
        std::vector<float> a, b, ar, br;
        run({{colour::FILTER, -300}, {colour::DRIVE, 500}, {colour::RATE, 300}}, a, ar);
        run({{colour::FILTER, -300}, {colour::DRIVE, 500}, {colour::RATE, 300}, {colour::BITS, 0}}, b, br);
        CHECK(std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
    }
    // shed() takes bits, then rate, then drive, then filter quality; the filter itself and every note stay
    {
        std::vector<float> ol, orr;
        colour::Patch p = run({{colour::FILTER, -300}, {colour::ENV, 600}, {colour::DRIVE, 500}, {colour::BITS, 500}, {colour::RATE, 500}}, ol, orr);
        const uint8_t order[] = {colour::kBits, colour::kRate, colour::kDrive, colour::kFilterEnv};
        uint16_t mask = 0;
        float prev = colour::cost(p);
        CHECK_IN(prev, 0.4, 0.8, "COLOUR all parts units");
        for (int r = 0; r < 4; ++r) {
            const uint8_t before = p.parts;
            mask |= (uint16_t)(1u << r);
            colour::shed(p, mask);
            CHECK((uint8_t)(before & ~p.parts) == order[r]);   // exactly the next part in the order, nothing else
            CHECK(colour::cost(p) < prev);
            prev = colour::cost(p);
        }
        CHECK(p.parts == colour::kFilter);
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
}

// An idle lane's COLOUR: the tail rings out exactly as zeros would, then the stage settles and a call touches no sample at all.
static void testColourIdle() {
    int16_t v[colour::kParams];
    for (int i = 0; i < colour::kParams; ++i) v[i] = colour::kParamDefs[i].def;
    v[colour::FILTER] = -400; v[colour::RESO] = 900; v[colour::DRIVE] = 300; v[colour::RATE] = 200;
    colour::Patch p;
    colour::compile(v, kSr, p);
    const std::vector<float> hit = enginehost::hitOnce(drum::kDesc, drum::findPreset("SNARE")->v, ms(300));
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
