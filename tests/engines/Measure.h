// What the engine tests measure, shared by every tests/engines/test_<engine>.cpp: the checks, the sound measures its kBounds are written
// in, and the 16-bit WAV goldens. Header-only: each test is its own executable.
// Decay is the time to -60 dB from the peak. The centroid is weighted by power: by magnitude, a decaying tone's skirts pull it up.
#pragma once
#include <cctype>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "../core/IdList.h"
#include "EngineHost.h"
#include "engines/Engine.h"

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
inline std::string here() {
    std::string f = __FILE__;   // this header sits next to the tests
    const size_t k = f.find_last_of('/');
    return k == std::string::npos ? std::string(".") : f.substr(0, k);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Measures
inline int ms(double t) { return (int)std::lround(t * 0.001 * kSr); }
inline double dbfs(double a) { return 20.0 * std::log10(a > 1e-12 ? a : 1e-12); }
// The peak bounds are a velocity-127 hit's from when level followed velocity in a line; dsp::velGain puts such a hit this much higher, over a
// normal one's unmoved level (floats: nothing clips before the master limiter), so the bounds are held against the hit less it.
constexpr double kAccentGain = 1.27;   // dsp::velGain(127)
inline double lineDb(double peak) { return dbfs(peak / kAccentGain); }
inline double peakOf(const std::vector<float>& x, int* at = nullptr) {
    double p = 0; int ai = 0;
    for (size_t i = 0; i < x.size(); ++i) if (std::fabs(x[i]) > p) { p = std::fabs(x[i]); ai = (int)i; }
    if (at) *at = ai;
    return p;
}
inline double maxJump(const std::vector<float>& x, int from, int to) {
    double j = 0;
    for (int i = from < 1 ? 1 : from; i < to && i < (int)x.size(); ++i) j = std::fmax(j, std::fabs((double)x[i] - x[i - 1]));
    return j;
}
// Seconds until the last sample at or above 1e-3 of the peak (-60 dB).
inline double decay60(const std::vector<float>& x) {
    const double thr = 1e-3 * peakOf(x);
    int last = 0;
    for (size_t i = 0; i < x.size(); ++i) if (std::fabs(x[i]) >= thr) last = (int)i;
    return last / (double)kSr;
}
inline void fft(std::vector<std::complex<double>>& a) {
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
inline Spectrum spectrum(const std::vector<float>& x, int n) {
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
inline double centroid(const std::vector<float>& x, int n, bool byMagnitude = false) {
    const Spectrum s = spectrum(x, n);
    double num = 0, den = 0;
    for (size_t i = 1; i < s.mag.size(); ++i) {
        const double w = byMagnitude ? s.mag[i] : s.mag[i] * s.mag[i];
        num += w * (double)i * s.hzPerBin; den += w;
    }
    return den > 0 ? num / den : 0;
}
// Share of the energy (power) below `lo` Hz and above `hi` Hz.
inline void energySplit(const std::vector<float>& x, int n, double lo, double hi, double& below, double& above) {
    const Spectrum s = spectrum(x, n);
    double tot = 0, b = 0, a = 0;
    for (size_t i = 1; i < s.mag.size(); ++i) {
        const double p = s.mag[i] * s.mag[i], f = (double)i * s.hzPerBin;
        tot += p; if (f < lo) b += p; if (f > hi) a += p;
    }
    below = b / tot; above = a / tot;
}
// Frequency from upward zero crossings in [t0, t1) seconds.
inline double pitchHz(const std::vector<float>& x, double t0, double t1) {
    const int a = (int)(t0 * kSr), b = (int)(t1 * kSr);
    int first = -1, last = -1, count = 0;
    for (int i = a + 1; i < b && i < (int)x.size(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f) { if (first < 0) first = i; last = i; ++count; }
    return count > 1 ? (count - 1) * (double)kSr / (double)(last - first) : 0.0;
}
// Peaks of the 1 ms envelope in the first `untilMs`: a frame louder than every frame within 3 ms of it and above a quarter of the peak.
inline std::vector<double> peaksMs(const std::vector<float>& x, double untilMs) {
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
inline bool allClean(const std::vector<float>& x) {
    for (float v : x) if (!std::isfinite(v) || (v != 0.0f && std::fpclassify(v) == FP_SUBNORMAL)) return false;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Goldens: 16-bit mono WAV, so they can be listened to. Tolerance 1e-3 (contract C3 rule 7: float output is toleranced; FMA alone moves 3e-4).
constexpr double kGoldenTol = 1e-3;
inline bool writeWav(const std::string& path, const std::vector<float>& x) {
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
inline bool readWav(const std::string& path, std::vector<float>& x) {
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


// The rows every engine preset holds (kernel bounds, "Across all presets"): clean, no DC, idle in time, the same every hit, segment sizes do
// not matter, velocity, and a declicked re-strike. x is the preset's single hit at velocity 127; dec its measured -60 dB time in seconds.
inline void checkHit(const engines::EngineDesc& d, const int16_t* v, const std::vector<float>& x, double dec, double tail, float declickMs) {
    // Clean: no NaN or denormal, no DC in the tail, idle within 1.5 x the decay.
    CHECK(allClean(x));
    {
        const int a = (int)(dec * 0.5 * kSr), z = (int)(dec * kSr);
        double dc = 0;
        for (int i = a; i < z; ++i) dc += x[(size_t)i];
        dc /= (double)(z - a > 0 ? z - a : 1);
        CHECK_IN(std::fabs(dc) / kAccentGain, 0, 1e-3, "|DC| over the tail");
        double whole = 0;
        for (int i = 0; i < z; ++i) whole += x[(size_t)i];
        CHECK_IN(std::fabs(whole / (z > 0 ? z : 1)) / kAccentGain, 0, 1e-3, "|DC| over the whole hit (lanes sum: offsets add up in the mix)");
        enginehost::Lane L(d, v);
        L.strike(127);
        std::vector<float> buf((size_t)ms(3000), 0.0f);
        int idleAt = -1;
        for (int i = 0; i + enginehost::kSeg <= (int)buf.size(); i += enginehost::kSeg)   // whole segments only: a hit that never idles stops here
            if (!L.render(buf.data() + i, enginehost::kSeg)) { idleAt = i + enginehost::kSeg; break; }
        CHECK(idleAt > 0);
        CHECK_IN(idleAt / (double)kSr, 0, 1.5 * dec, "idle seconds (1.5 x decay)");
    }
    // Same every hit; identical second run; segment sizes do not matter.
    {
        const int gap = (int)(tail * 1.6 * kSr) + 1000;
        enginehost::Lane L(d, v);
        const std::vector<float> two = enginehost::play(L, {{0, 127, 60}, {gap, 127, 60}}, gap * 2);
        double diff = 0;
        for (int i = 0; i < gap; ++i) diff = std::fmax(diff, std::fabs((double)two[(size_t)i] - two[(size_t)(i + gap)]));
        CHECK_IN(diff, 0, 1e-4, "difference between two identical hits");
        const std::vector<float> again = enginehost::hitOnce(d, v, (int)x.size());
        const std::vector<float> bare = enginehost::hitOnce(d, v, (int)x.size());
        CHECK(std::memcmp(again.data(), bare.data(), bare.size() * sizeof(float)) == 0);
        enginehost::Lane S(d, v);
        const std::vector<float> seg = enginehost::play(S, {{0, 127, 60}}, (int)x.size(), {1, 3, 16, 7, 2, 11, 5, 16, 9});
        CHECK(std::memcmp(seg.data(), bare.data(), bare.size() * sizeof(float)) == 0);
    }
    // Velocity: 64 is 10 to 16 dB under 127 (12 by dsp::velGain, more where a soft hit is also a darker one), and the level rises with velocity.
    {
        const double p127 = peakOf(enginehost::hitOnce(d, v, ms(300), 127));
        const double p64 = peakOf(enginehost::hitOnce(d, v, ms(300), 64));
        CHECK_IN(dbfs(p127) - dbfs(p64), 10, 16, "dB from velocity 127 to 64");
        double prev = 0;
        bool rising = true;
        for (int vel = 1; vel <= 127; vel += 7) {
            const double p = peakOf(enginehost::hitOnce(d, v, ms(300), (uint8_t)vel));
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
        enginehost::Lane L(d, v);
        const std::vector<float> y = enginehost::play(L, hits, step * 9);
        double worst = 0;
        for (int k = 1; k < 8; ++k) worst = std::fmax(worst, maxJump(y, k * step, k * step + ms(declickMs) + enginehost::kSeg));
        CHECK_IN(worst / clean, 0, 1.5, "re-strike jump / clean jump");
        CHECK(allClean(y));
    }
}

// Each engine's WAV goldens (golden/<engine>_*.wav, the file name's prefix) hold at most this many bytes together: the folder grows with
// the registry, a fixed budget per engine instead of one cap renegotiated with every new engine (integrator, 2026-12-20). The exact tier
// (exact_engines.cpp) hashes every engine bit for bit; these WAVs are the toleranced cross-target check you can listen to.
constexpr uintmax_t kGoldenBytesPerEngine = 170 * 1024;
inline uintmax_t goldenBytes(const std::string& engine) {
    uintmax_t total = 0;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(here() + "/golden", ec)) {
        const std::string n = e.path().filename().string();
        if (n.rfind(engine + "_", 0) == 0 && e.path().extension() == ".wav") total += e.file_size(ec);
    }
    return total;
}

// The golden, pinned only once the bounds hold: the first min(0.5 s, 1.1 x tail) of x against tests/engines/golden/<file>.wav.
inline void checkGolden(const std::string& file, const std::vector<float>& x, double tail, bool update) {
    const int len = (int)std::fmin(ms(500), std::ceil(tail * 1.1 * kSr));   // at most 0.5 s: see kGoldenBytesPerEngine
    std::vector<float> g(x.begin(), x.begin() + len);
    for (float& s : g) s /= (float)kAccentGain;   // (a 16-bit file holds up to full scale)
    const std::string path = here() + "/golden/" + file + ".wav";
    const std::string engine = file.substr(0, file.find('_'));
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
    const uintmax_t bytes = goldenBytes(engine);
    CHECK(bytes > 0);   // the folder was read (a target that cannot list it would pass the budget unseen)
    CHECK_IN((double)bytes, 0, (double)kGoldenBytesPerEngine, (engine + "'s golden WAV bytes (kGoldenBytesPerEngine)").c_str());
}

// Depth is a bias, not a gate (design section 11): an engine over cap::kFacesPerKey on a key, or with a kLive parameter off its key's first
// face, prints a DEPTH line for the slice report and passes only with a row here. Each row is one sentence of reason; adding one needs a
// reason in the pull request.
struct DepthWaiver { const char* engine; const char* reason; };
constexpr DepthWaiver kDepthWaivers[] = {
    {"CATHODE", "it keeps all 72 of its values (full fidelity), so GLOBAL is a fourth BODY face until its MIDI CH and CLOCK move to the project"},
};
inline const char* depthWaiver(const char* engine) {
    for (const DepthWaiver& w : kDepthWaivers)
        if (w.engine && std::strcmp(w.engine, engine) == 0) return w.reason;
    return nullptr;
}

// A parameter that has left its engine's pages: a file still holds its value, and nobody can turn it. Its id stays, and it changes nothing.
struct Retired { const char* engine; const char* param; const char* reason; };
constexpr const char* kMoversDoIt = "the lane's movers do it (W100)";
constexpr Retired kRetired[] = {
    {"PRISM", "LFO RATE", kMoversDoIt}, {"PRISM", "LFO DEPTH", kMoversDoIt}, {"PRISM", "LFO DEST", kMoversDoIt}, {"PRISM", "LFO SHAPE", kMoversDoIt}, {"PRISM", "LFO FREE", kMoversDoIt},
};
inline bool retired(const char* engine, const char* param) {
    for (const Retired& r : kRetired) if (!std::strcmp(r.engine, engine) && !std::strcmp(r.param, param)) return true;
    return false;
}

// A listen point's place among its engine's is stored: a mover aims at it by its index, in songs, kits and presets (app/Mover.h), and the content files by
// its name (tools/movers.py). So the points are held like the knobs, to tests/core/ids/points.ids, which check_ids.py holds to main's: a point is appended,
// never moved, renamed or put before another. `unit`: the engine's name.
inline std::vector<IdRow> pointRows(const char* unit, const engines::ListenPoint* pt) {
    std::vector<IdRow> r;
    std::string key = unit;
    for (char& c : key) c = c == ' ' ? '_' : (char)std::tolower((unsigned char)c);
    for (int i = 0; i < cap::kListenPoints; ++i) {
        if (!pt[i].name) continue;
        std::string name = pt[i].name;
        for (char& c : name) if (c == ' ') c = '_';
        r.push_back({key + "." + std::to_string(i), name});
    }
    return r;
}
inline void checkPoints(const char* unit, const engines::ListenPoint* pt) {
    const std::string e = checkIdList(here() + "/../core/ids/points.ids", pointRows(unit, pt));
    if (!e.empty()) std::printf("FAIL %s\n", e.c_str());
    CHECK(e.empty());
    for (int i = 1; i < cap::kListenPoints; ++i) CHECK(!pt[i].name || pt[i - 1].name);   // no gap: a new point is the next one
}

// C3's descriptor rules (frozen at S11): caps, ranges, list names, pages over real parameters, every parameter on exactly one page (hard; one in kRetired on none), and
// the depth bias above (reported; fails without a waiver row). The host's shared COLOUR page is face one of the Colour key, so an engine's own
// Colour pages are deeper faces.
inline void checkDescriptor(const engines::EngineDesc& d) {
    using namespace engines;
    CHECK(fitsCaps(d));
    checkPoints(d.name, d.listen);
    CHECK(d.nPages >= 2 && d.pages[0].group == Group::Excite && d.pages[1].group == Group::Body);   // EXCITE, BODY first
    for (int i = 0; i < d.nParams; ++i) {
        const ParamDef& p = d.params[i];
        CHECK(p.name && p.lo <= p.def && p.def <= p.hi);
        CHECK((p.show == core::Display::List) == (p.list != nullptr));
        if (p.list) for (int k = 0; k <= p.hi - p.lo; ++k) CHECK(p.list[k] != nullptr);
    }
    std::vector<int> onPage((size_t)d.nParams, 0);
    int faces[] = {0, 0, 1};   // Excite, Body, Colour (the host's page is the Colour key's face one)
    static_assert(sizeof faces / sizeof faces[0] == (int)Group::Colour + 1, "a face count per Group");
    int deep = 0;
    for (int pg = 0; pg < d.nPages; ++pg) {
        const PageDef& page = d.pages[pg];
        const int face = faces[(int)page.group]++;
        for (uint8_t k : page.knob) {
            CHECK(k == kNoParam || k < d.nParams);
            if (k == kNoParam || k >= d.nParams) continue;
            ++onPage[k];
            if (face > 0 && (d.params[k].flags & core::kLive)) { std::printf("DEPTH %s: live %s is on face %d of its key\n", d.name, d.params[k].name, face + 1); ++deep; }
        }
    }
    std::vector<int> named((size_t)d.nPages, 0);
    for (int pg = 0; pg < d.nPages; ++pg) {   // the page behind: another of this group, on neither side twice, and a name keeps its place
        const int to = d.pages[pg].behind;
        if (to == kNoPage) continue;
        CHECK(to < d.nPages && to != pg);
        if (to >= d.nPages) continue;
        CHECK(d.pages[to].group == d.pages[pg].group && d.pages[to].behind == kNoPage && ++named[(size_t)to] == 1);
        for (int a = 0; a < cap::kPageKnobs; ++a)
            for (int b = 0; b < cap::kPageKnobs; ++b) {
                const uint8_t front = d.pages[pg].knob[a], back = d.pages[to].knob[b];
                if (a != b && front < d.nParams && back < d.nParams) CHECK(std::strcmp(d.params[front].name, d.params[back].name) != 0);
            }
    }
    for (int g = 0; g <= (int)Group::Colour; ++g)
        if (faces[g] > cap::kFacesPerKey) { std::printf("DEPTH %s: %d faces behind key %d (bias: %d)\n", d.name, faces[g], g, cap::kFacesPerKey); ++deep; }
    if (deep) {
        const char* why = depthWaiver(d.name);
        if (why) std::printf("DEPTH %s: waived, %s\n", d.name, why);
        else std::printf("FAIL %s: over the depth bias with no row in kDepthWaivers (tests/engines/Measure.h)\n", d.name);
        CHECK(why != nullptr);
    }
    for (int i = 0; i < d.nParams; ++i) CHECK(onPage[(size_t)i] == (retired(d.name, d.params[i].name) ? 0 : 1));
    if (d.chord.param == kNoParam) CHECK(!d.chord.whole && !d.chord.forStep);
    else {
        CHECK(d.chord.param < d.nParams && d.chord.whole);
        const ParamDef& p = d.params[d.chord.param];
        CHECK(p.lo >= 0 && p.hi < 32 && !d.chord.isWhole(p.def));   // count-ok: ChordKnob::whole's bits. The default is a single note
        for (int now = p.lo; d.chord.forStep && now <= p.hi; ++now)
            for (uint32_t classes = 1; d.chord.isWhole(now) && classes < 1u << 12; classes += 2) {   // count-ok: every chord of an octave's notes, the root in it
                const int v = d.chord.forStep(now, classes);
                CHECK(v == now || v == p.def || d.chord.isWhole(v));
            }
    }
    for (int k = 0; k < d.presets.count; ++k) {   // needs and nameNow answer for every knob, in every preset, in words
        const int16_t* v = d.presets.values(k);
        for (int i = 0; i < d.nParams; ++i) {
            const char* waits = d.needs ? d.needs(v, i) : nullptr;
            CHECK(!waits || *waits);
            const char* name = d.nameNow ? d.nameNow(v, i) : nullptr;
            CHECK(!name || *name);
        }
    }
}
