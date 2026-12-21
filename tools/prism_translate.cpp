// prism_translate: maps every CATHODE preset in the library onto PRISM and grades how close the translation sounds (#366, N-C3).
//
//   prism_translate [--search] [--only ID] [--wav DIR] > report.tsv   (--only also picks one factory lane by its id)
//   prism_translate --factory [--wav DIR]     the same for the firmware's own CATHODE lanes (NEW, the factory projects, the demo sets, stress,
//                                             the exact scene): what the CATHODE retirement (N-C5) has to move. The id column is project*100 + lane
//   prism_translate --library [--wav DIR]     PRISM's own presets in the library: level, peak and cost at notes 36, 48, 60 and 72
//
// Card banks: PRISM renders with the baked pack (DBOY_BANKS, default content/data/banks/BANKS.NPK), so a translation with BANK >= 0 plays its bank.
// The library is what the card is given (tests/app/PresetHost.h). Banks load from DBOY_WTP_DIR (default content/data/wtp: tools/check_all.sh
// makes it with wt_pyramid). For each preset: its CATHODE values -> audio::makePatch -> lean::makeParams (the voice the board plays) -> PRISM
// values by the rules in translate() below. Both are rendered through their C3 rows (engines/Engine.h) at notes 40 and 64, velocity 100, held
// 1 s then released, and graded with docs/LEAN_VOICE.md "Grading against the old voice": level, a 256-sample envelope, third-octave bands
// smoothed over 6 frames. A: level <= 1 dB, envelope worst <= 2.5 dB, spectrum mean <= 1.5 dB, p95 <= 4 dB. B: 2.5 / 5 / 3 / 8. Else C.
// PRISM has no level knob (a preset keeps the lane's LEVEL), so one gain per preset (both notes) is matched first and reported as `trim`;
// the level that is graded is what is left per note.
// --search: also tries the oscillator macros the rules could not pin (MODEL, SHAPE, TIMBRE, MORPH on a small grid around the rule's pick)
// and keeps the best: what PRISM can reach, against what the rules reach. Offline only (minutes); not in CI.
// --wav DIR: one WAV per preset at note 64, CATHODE then PRISM (the twin when there is one), for listening.
//   prism_translate --migrate OUT --src DIR [--src DIR...]   the bulk migration (N-C5): every CATHODE .PRS in each DIR, the built-in CATHODE
//                                             presets and the factory lanes, translated; each card preset written as a PRISM v2 file to
//                                             OUT/<DIR's name>/ (same id, name, role, file name: it replaces the CATHODE file when CATHODE goes), and
//                                             one row per preset to OUT/report.tsv (pass, the grades, why it fails). tools/cathode_migrate.py runs it.
//                                             A preset passes when both notes grade A or B with one release window let off (PR 524's rule).
//                                             The rule's gain match is kept as the file's COLOUR LEVEL (PM_LEVEL) when it is 0.5 dB or more.
// Output: one TSV row per preset and note, then a summary on stderr. The gaps column names what the rules dropped (see kGapNames).
// Tuning a rule (env): PT_SET="4=300,14=0" overrides PRISM values after translate(); PT_LEAN=1 prints each preset's lean values; PT_BANDS=1 the
// signed PRISM - CATHODE difference per third-octave band; PT_DUMP=1 both voices' bands at the loudest frame; PT_BANDS_TO=N grades the bands
// under N only (diagnostic: what a PRISM change would win); PT_CSET="43=0" sets CATHODE values first (page * 8 + knob), to test whether a
// gap is what fails a preset (zeroing GRIT DRIFT, COMPAND, LOOP ERR and WOW, 43, 41, 44, 45, changed no pass; they map 1:1 to PRISM's GRIT
// stage now). kx("PT_...") marks a factor fitted over the library; set it to sweep.
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <complex>
#include <string>
#include <vector>

#include "../tests/app/PresetHost.h"
#include "app/Model.h"
#include "app/PresetFile.h"
#include "app/Roles.h"
#include "app/WaveLib.h"
#include "audio/PatchMap.h"
#include "audio/WaveBanks.h"
#include "audio/WaveStore.h"
#include "engines/Cathode.h"
#include "engines/Prism.h"
#include "lean/LeanPart.h"

namespace {

namespace pr = engines::prism;
constexpr float kSr = 44100.0f;
constexpr int kSeg = 16;
constexpr int kHold = 44096, kTail = 44096, kLen = kHold + kTail;   // about 1 s each, whole segments
constexpr int kVel = 100;
constexpr int kNotes[2] = {40, 64};

// ---- banks, as tests/lean/ref_render.cpp loads them (the firmware's own WaveStore)
struct StdioWaves : audio::WaveFile {
    std::string dir;
    FILE* f = nullptr;
    bool open(int bank) override {
        char n[64];
        snprintf(n, sizeof n, "/wt%03d.wtp", bank);
        f = fopen((dir + n).c_str(), "rb");
        return f != nullptr;
    }
    bool read(void* dst, size_t bytes) override { return f && fread(dst, 1, bytes, f) == bytes; }
    void close() override { if (f) fclose(f); f = nullptr; }
};

audio::SharedTables* gTables = nullptr;
StdioWaves gFiles;
audio::WaveStore gStore;
audio::WaveBanks* gBanks = nullptr;   // PRISM's card banks (DBOY_BANKS, default content/data/banks/BANKS.NPK; tools/check_all.sh bakes it)

struct FilePack : storage::NpkSource {
    FILE* f = nullptr;
    uint32_t n = 0;
    uint32_t size() override { return n; }
    bool readAt(uint32_t at, void* dst, uint32_t k) override { return f && fseek(f, (long)at, SEEK_SET) == 0 && fread(dst, 1, k, f) == k; }
} gPack;

bool loadBanks(const int b[2]) {
    uint8_t bits[(app::kWaveBanks + 7) / 8] = {};
    for (int s = 0; s < 2; ++s) if (b[s] >= 0) bits[b[s] >> 3] |= (uint8_t)(1u << (b[s] & 7));
    static uint32_t now = 0;
    gStore.want(bits, now += 100000);   // the first call lets go of the last preset's banks, the second (later) loads into the freed slots
    gStore.want(bits, now += 100000);
    for (int s = 0; s < 2; ++s) if (b[s] >= 0 && !gTables->bank[b[s]]) return false;
    return true;
}

int gEarlier = 0;   // notes the lane played before this one (PT_CONTROL)

// ---- one C3 lane: a voice, its patch, its arena; mono out (a stereo engine's two sides averaged)
std::vector<float> render(const engines::EngineDesc& d, const int16_t* values, int note) {
    alignas(16) static unsigned char patch[cap::kPatchBytes], voice[cap::kVoiceBytes];
    std::vector<unsigned char> arena(d.arenaBytes ? d.arenaBytes : 16);
    memset(patch, 0, sizeof patch);
    memset(voice, 0, sizeof voice);
    engines::HitCtx ctx{kSr, gTables, nullptr, arena.data(), gBanks};
    if (gBanks && d.id == core::unit::Prism) {   // its card banks (BANK, O2 BANK) in slots before it compiles (one load a call)
        const int16_t ids[] = {values[pr::BANK], values[pr::O2_BANK]};
        constexpr int kIds = (int)(sizeof ids / sizeof ids[0]);
        for (int i = 0; i <= kIds && !gBanks->want(ids, kIds); ++i) {}
    }
    d.init(d.arenaBytes ? arena.data() : nullptr, ctx);
    d.compile(values, ctx, patch);
    core::NoteEvent ev{};
    ev.step = core::kNoStep; ev.note = (int8_t)note; ev.vel = kVel; ev.ratchet = 1; ev.gate = 0xFFFF;   // held until release()
    if (gEarlier > 0) {   // a later note of a running lane: the lane's note count and generator moved on (the drift's seed and beat phase)
        alignas(16) static unsigned char scratch[cap::kVoiceBytes];
        for (int k = 0; k < gEarlier; ++k) { memset(scratch, 0, sizeof scratch); d.start(scratch, patch, ev, ctx); }
    }
    d.start(voice, patch, ev, ctx);
    engines::ModIn mod{};
    std::vector<float> out(kLen, 0.0f);
    float l[kSeg], r[kSeg];
    void* vs[1] = {voice};
    const bool mono = d.flags & engines::kMono;
    for (int i = 0; i < kLen; i += kSeg) {
        if (i == kHold) d.release(voice);
        memset(l, 0, sizeof l); memset(r, 0, sizeof r);
        d.render(vs, 1, patch, mod, l, mono ? nullptr : r, kSeg);
        mod.t += kSeg;
        for (int j = 0; j < kSeg; ++j) out[(size_t)(i + j)] = mono ? l[j] : 0.5f * (l[j] + r[j]);
    }
    return out;
}

// ---- the grade (docs/LEAN_VOICE.md)
float kx(const char* n, float d = 1.0f) { const char* e = getenv(n); return e ? (float)atof(e) : d; }   // a rule's factor, swept while tuning
std::string gWho;   // the preset being graded, for the PT_BANDS lines
void fft(std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const float ang = -2.0f * (float)M_PI / (float)len;
        const std::complex<float> wl(cosf(ang), sinf(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w(1.0f, 0.0f);
            for (size_t k = 0; k < len / 2; ++k) {
                const std::complex<float> u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

constexpr int kFft = 2048, kHop = 1024, kBands = 25, kSmooth = 6;   // third-octave bands from 63 Hz to 16 kHz
constexpr float kFloorDb = 50.0f;                                   // below the reference's loudest frame/band by this: not graded

std::vector<std::vector<float>> bandPowers(const std::vector<float>& x) {
    static std::vector<float> win;
    if (win.empty()) { win.resize(kFft); for (int i = 0; i < kFft; ++i) win[(size_t)i] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * (float)i / kFft); }
    std::vector<std::vector<float>> frames;
    std::vector<std::complex<float>> a(kFft);
    for (size_t at = 0; at + kFft <= x.size(); at += kHop) {
        for (int i = 0; i < kFft; ++i) a[(size_t)i] = x[at + (size_t)i] * win[(size_t)i];
        fft(a);
        std::vector<float> b(kBands, 0.0f);
        for (int k = 0; k < kBands; ++k) {
            const float fc = 63.0f * powf(2.0f, (float)k / 3.0f);
            int lo = (int)ceilf(fc * powf(2.0f, -1.0f / 6.0f) * kFft / kSr), hi = (int)floorf(fc * powf(2.0f, 1.0f / 6.0f) * kFft / kSr);
            if (hi < lo) hi = lo = (int)lroundf(fc * kFft / kSr);
            for (int i = lo; i <= hi && i < kFft / 2; ++i) b[(size_t)k] += std::norm(a[(size_t)i]);
        }
        frames.push_back(b);
    }
    std::vector<std::vector<float>> sm(frames.size(), std::vector<float>(kBands, 0.0f));   // smoothed over 6 frames, in power
    for (size_t f = 0; f < frames.size(); ++f) {
        const size_t f0 = f + 1 >= kSmooth ? f + 1 - kSmooth : 0;
        for (int k = 0; k < kBands; ++k) {
            float s = 0;
            for (size_t g = f0; g <= f; ++g) s += frames[g][(size_t)k];
            sm[f][(size_t)k] = 10.0f * log10f(s / (float)(f - f0 + 1) + 1e-20f);
        }
    }
    return sm;
}

// envTol / gradeTol: the same with one release window let off (integrator, 2026-12-21): at most one 256-sample window per note, after
// note-off, whose two neighbours both pass (<= B's 5 dB). About 5 ms of release: it shows a release that starts a block late, not a
// different sound. Reported beside the strict grade, never instead of it; the CATHODE removal counts it only where it is the sole failure.
// envWide / gradeWide: the envelope from 512-sample windows at a 256 hop (PRISM thread, 2026-12-21). A pulse wave through a band-pass is two
// spikes a period; where the period sits near 256 samples (note 40) a 256-sample window can hold none and reads 20 dB low, so 0.8 cents of
// tuning beats into a 23 dB "error" that repeats every ~5,900 samples. Reported beside the others; not counted until the integrator agrees.
struct Score { float level, envWorst, specMean, specP95; char grade; float envTol; char gradeTol; float envWide; char gradeWide; };

char gradeOf(const Score& s) {
    const float lv = fabsf(s.level);
    if (lv <= 1.0f && s.envWorst <= 2.5f && s.specMean <= 1.5f && s.specP95 <= 4.0f) return 'A';
    if (lv <= 2.5f && s.envWorst <= 5.0f && s.specMean <= 3.0f && s.specP95 <= 8.0f) return 'B';
    return 'C';
}

double energy(const std::vector<float>& x) { double e = 0; for (float v : x) e += (double)v * v; return e; }

// ref: the CATHODE render; y: PRISM's, already times the preset's gain.
Score grade(const std::vector<float>& ref, const std::vector<float>& y) {
    Score s{};
    s.level = (float)(10.0 * log10((energy(y) + 1e-20) / (energy(ref) + 1e-20)));
    // envelope: 256-sample RMS in dB, both clamped at the floor under the reference's loudest frame
    constexpr int kEnv = 256;
    std::vector<float> er, ey;
    for (size_t at = 0; at + kEnv <= ref.size(); at += kEnv) {
        double a = 0, b = 0;
        for (int i = 0; i < kEnv; ++i) { a += (double)ref[at + (size_t)i] * ref[at + (size_t)i]; b += (double)y[at + (size_t)i] * y[at + (size_t)i]; }
        er.push_back((float)(10.0 * log10(a / kEnv + 1e-20))); ey.push_back((float)(10.0 * log10(b / kEnv + 1e-20)));
    }
    const float top = *std::max_element(er.begin(), er.end()), fl = top - kFloorDb;
    if (getenv("PT_DUMP")) for (size_t i = 0; i < er.size(); i += 8) fprintf(stderr, "env %4zu %7.1f %7.1f\n", i, er[i], ey[i]);
    std::vector<float> ed(er.size(), 0.0f);
    for (size_t i = 0; i < er.size(); ++i) {
        if (er[i] < fl && ey[i] < fl) continue;
        ed[i] = fabsf(std::max(er[i], fl) - std::max(ey[i], fl));
        s.envWorst = std::max(s.envWorst, ed[i]);
    }
    {   // the wide envelope
        constexpr int kWide = 2 * kEnv;
        std::vector<float> wr, wy;
        for (size_t at = 0; at + kWide <= ref.size(); at += kEnv) {
            double a = 0, b = 0;
            for (int i = 0; i < kWide; ++i) { a += (double)ref[at + (size_t)i] * ref[at + (size_t)i]; b += (double)y[at + (size_t)i] * y[at + (size_t)i]; }
            wr.push_back((float)(10.0 * log10(a / kWide + 1e-20))); wy.push_back((float)(10.0 * log10(b / kWide + 1e-20)));
        }
        const float wfl = *std::max_element(wr.begin(), wr.end()) - kFloorDb;
        for (size_t i = 0; i < wr.size(); ++i)
            if (wr[i] >= wfl || wy[i] >= wfl) s.envWide = std::max(s.envWide, fabsf(std::max(wr[i], wfl) - std::max(wy[i], wfl)));
    }
    size_t letOff = ed.size();   // the one release window let off, if any: the worst one there whose neighbours pass
    for (size_t i = (size_t)kHold / kEnv + 1; i + 1 < ed.size(); ++i)
        if (ed[i - 1] <= 5.0f && ed[i + 1] <= 5.0f && (letOff == ed.size() || ed[i] > ed[letOff])) letOff = i;
    for (size_t i = 0; i < ed.size(); ++i) if (i != letOff) s.envTol = std::max(s.envTol, ed[i]);
    if (getenv("PT_ENV")) for (size_t i = 0; i < ed.size(); ++i) if (ed[i] > 2.5f) fprintf(stderr, "envd %zu %.1f (ref %.1f y %.1f fl %.1f)%s\n", i, ed[i], er[i], ey[i], fl, i == letOff ? " let off" : "");
    // spectrum: per frame and band, the same floor under the reference's loudest band
    const auto br = bandPowers(ref), by = bandPowers(y);
    float btop = -1e9f;
    for (const auto& f : br) for (float v : f) btop = std::max(btop, v);
    const float bfl = btop - kFloorDb;
    if (getenv("PT_DUMP"))
        for (int k = 0; k < kBands; ++k) {
            size_t f = 0;   // the reference's loudest frame
            for (size_t g = 0; g < br.size(); ++g) if (*std::max_element(br[g].begin(), br[g].end()) > *std::max_element(br[f].begin(), br[f].end())) f = g;
            fprintf(stderr, "band %5.0f Hz %7.1f %7.1f\n", 63.0f * powf(2.0f, (float)k / 3.0f), br[f][(size_t)k], by[f][(size_t)k]);
        }
    if (getenv("PT_BANDS")) {   // the signed PRISM - CATHODE difference per band, averaged over the graded frames: a mapping's bias
        fprintf(stderr, "bands %s", gWho.c_str());
        for (int k = 0; k < kBands; ++k) {
            double sum = 0; int n = 0;
            for (size_t f = 0; f < br.size(); ++f) {
                const float a = br[f][(size_t)k], b = by[f][(size_t)k];
                if (a < bfl && b < bfl) continue;
                sum += std::max(b, bfl) - std::max(a, bfl); ++n;
            }
            fprintf(stderr, " %.1f", n ? sum / n : 0.0);
        }
        fprintf(stderr, "\n");
    }
    std::vector<float> d;
    const int graded = (int)kx("PT_BANDS_TO", (float)kBands);   // diagnostic only: grade the bands under this one (what a PRISM change would win)
    for (size_t f = 0; f < br.size(); ++f)
        for (int k = 0; k < graded; ++k) {
            const float a = br[f][(size_t)k], b = by[f][(size_t)k];
            if (a < bfl && b < bfl) continue;
            d.push_back(fabsf(std::max(a, bfl) - std::max(b, bfl)));
        }
    if (!d.empty()) {
        double sum = 0;
        for (float v : d) sum += v;
        s.specMean = (float)(sum / (double)d.size());
        std::sort(d.begin(), d.end());
        s.specP95 = d[(size_t)((double)(d.size() - 1) * 0.95)];
    }
    s.grade = gradeOf(s);
    Score t = s;
    t.envWorst = s.envTol;
    s.gradeTol = gradeOf(t);
    t.envWorst = s.envWide;
    s.gradeWide = gradeOf(t);
    return s;
}

// ---- the translation
enum Gap : uint32_t {
    kGapBank = 1, kGapRing = 2, kGapFilter2 = 4, kGapGrit = 8, kGapNotch = 16, kGapHpf = 32, kGapLfoAmp = 64, kGapOsc2 = 128,
    kGapSubPitch = 256, kGapLfoSquare = 512, kGapNoiseOnly = 1024, kGapPd = 2048, kGapMissingBank = 4096, kGapStack = 8192,
};
const char* const kGapNames[] = {"bank", "ring", "filter2", "grit", "notch", "hpf", "lfo-amp", "osc2-interval", "sub-pitch", "lfo-square",
                                 "noise-only", "pd", "bank-missing", "stack"};
constexpr int kGapCount = (int)(sizeof kGapNames / sizeof kGapNames[0]);

enum Kind { kSine, kTri, kSaw, kSqr, kBank };
Kind kindOf(const lean::Params& P, int s) {
    if (P.bank[s] >= 0) return kBank;
    const float p = P.pos[s];
    if (p > 0.9f) return kSine;
    if (p > 0.5f) return kTri;
    if (p < 0.1f) return kSaw;
    return kSqr;
}

int clampTo(int i, float x) {
    const core::ParamDef& d = pr::kDesc.params[i];
    const int v = (int)lroundf(x);
    return v < d.lo ? d.lo : (v > d.hi ? d.hi : v);
}
float permille(float u) { return 1000.0f * (u < 0 ? 0 : (u > 1 ? 1 : u)); }

// CATHODE (as the lean voice reads it) -> PRISM. Returns the gaps: what the lean voice does that the rules dropped.
uint32_t translate(const lean::Params& P, int16_t v[pr::kParams]) {
    uint32_t gaps = 0;
    for (int i = 0; i < pr::kParams; ++i) v[i] = pr::kDesc.params[i].def;
    // the oscillator: the louder one leads, the other is a detuned twin, a sync master, or dropped
    // A bank beside a basic shape leads whatever the levels: PRISM's OSC 2 plays VA's shapes and a sine but no bank, so the bank takes
    // WAVETABLE (BANK) and the other plays as OSC 2. Before, the quieter bank was dropped (the osc2-interval gap). Only while the bank is at
    // least half as loud: OSC 2 tops out at the lead's level, and a quieter bank was better dropped (Mask Chew passes that way).
    const int louder = P.level[1] > P.level[0] ? 1 : 0, bk = P.bank[0] >= 0 ? 0 : 1;
// A louder phase-distorted sine keeps the lead: PD plays it, the bank goes on OSC 2 (O2 BANK). As OSC 2 it would be a plain sine.
    // CATHODE's LFO moves the bank's position there; PRISM can't move OSC 2's, so it moves the PD amount: the motion stays, on the other oscillator.
    const bool pdLeads = P.pd[1 - bk] && louder == 1 - bk;
    const bool bankLeads = !pdLeads && (P.bank[0] >= 0) != (P.bank[1] >= 0) && P.level[1 - bk] > 0.05f && P.level[bk] >= kx("PT_BANK_LEAD", 0.5f) * P.level[1 - bk];
    // CATHODE stacks osc 1 alone, and only SUPERSAW stacks VA's waves here: a stacked osc 1 leads even a little under osc 2 (0.6 and up; OSC 2
    // tops out near the lead's level)
    const Kind k0 = kindOf(P, 0);
    const bool stackLeads = P.unison > 1 && P.uniDetune > 0.0f && P.ring <= 0.0f && P.sync <= 0.0f && (k0 == kSaw || k0 == kSqr || k0 == kTri) &&
                            P.level[0] >= kx("PT_STACK_LEAD", 0.6f) * P.level[1];
    const int d = stackLeads ? 0 : bankLeads ? bk : louder, o = 1 - d;
    const Kind kd = kindOf(P, d), ko = kindOf(P, o);
    const bool twin = bankLeads || (P.level[o] > 0.15f * P.level[d] && P.level[o] > 0.05f);
    const float dSemis = P.semis[d] - P.semis[o];
    const bool noiseOnly = P.level[0] < 0.02f && P.level[1] < 0.02f;   // OSC LEVEL off: the noise (and sub) alone
    float pitch = P.semis[d], timbre = 0, morph = 0, shape = 0;
    int model = pr::kVa, bank = -1, stack = 0;
    if (kd == kBank) {
        model = pr::kWavetable;
        bank = P.bank[d];       // the card bank (BANK; the catalogue id CATHODE names); no pack: GLASS, the first built-in bank
        if (!gBanks || !gBanks->has(bank)) gaps |= kGapBank;
        shape = 0.0f;
        timbre = P.pos[d];
        // CATHODE's unison on the bank: WAVETABLE's STACK, member for member. The lean voice stacks osc 1 alone (LeanPart.cpp ph1u), and a live
        // ring or sync collapses it, so a bank on osc 2 plays one voice there too
        if (P.unison > 1 && P.uniDetune > 0.0f && d == 0 && P.ring <= 0.0f && P.sync <= 0.0f && kx("PT_WT_STACK", 1) > 0) {
            stack = P.unison;
            v[pr::STACK_DET] = (int16_t)clampTo(pr::STACK_DET, permille(P.uniDetune));   // 1000: 100 cents across the stack, lean's uniDetune
            v[pr::STACK_MIX] = (int16_t)clampTo(pr::STACK_MIX, permille(P.uniBlend));    // the side members' level
        }
    } else if (P.unison > 1 && P.uniDetune > 0.0f && d == 0 && (!twin || kx("PT_STACK_TWIN", 1) > 0) && (kd == kSaw || kd == kSqr || kd == kTri) && kx("PT_STACK", 1) > 0) {
        model = pr::kSupersaw;   // STACK: CATHODE's own unison, member for member (detune, side level, start phases)
        stack = P.unison;
        shape = P.uniDetune;
        timbre = kd == kTri ? 0.0f : kd == kSaw ? 1.0f / 3.0f : 2.0f / 3.0f;
        morph = P.uniBlend;
    } else if (P.unison > 1 && d == 0 && kd == kSqr && !twin) {
        // a square stack: SUPERSAW's saws add the even harmonics a square has none of (30+ dB p95); VA's square and its detuned twin keep
        // the odd series. TIMBRE sets the pair 3 + 45 t^2 cents apart: the stack's whole width, det * 100.
        const float cents = P.uniDetune * 100.0f;
        shape = 2.0f / 3.0f;
        timbre = cents <= 3.0f ? 0.05f : sqrtf(std::min(1.0f, (cents - 3.0f) / 45.0f));
    } else if (P.unison > 1 && d == 0 && (kd == kSaw || kd == kSqr)) {
        model = pr::kSupersaw;
        // the lean stack's N saws sit at det * 100 * (k / (N - 1) - 0.5) cents (LeanPart.cpp), its outer pair at det * 50; SUPERSAW's pairs
        // sit at 0.34, 0.67 and 1.0 of 90 SHAPE^1.5 cents (Prism.cpp kSawSpread), TIMBRE adding a pair a third. So the stack's outer pair is
        // SUPERSAW's last one: x2 and x3 one pair, x4 two (a twin adds one, wider by 1.3). The rule once played x3 as five saws with the
        // outer pair a third too narrow.
        int pairs = P.unison <= 3 ? 1 : 2;
        float cents = P.uniDetune * 50.0f;
        if (twin && fabsf(dSemis) < 0.5f && pairs < 3) { ++pairs; cents *= 1.3f; }
        static const float kOuter[4] = {1.0f, 0.34f, 0.67f, 1.0f};
        shape = powf(std::min(cents / kOuter[pairs] / 90.0f, 1.0f), 2.0f / 3.0f);
        timbre = (float)pairs / 3.0f;
        morph = P.uniBlend;
    } else if (kd == kSine && !P.pd[d]) {
        model = pr::kAdditive;   // SHAPE 0: the fundamental alone, a pure sine (FOLD's TIMBRE 0 is a rounded one)
        shape = 0.0f;
    } else if (kd == kSine) {
        model = pr::kPd;   // CATHODE's phase distortion itself (Prism.cpp pdBlock = lean pdTick): TIMBRE the amount, SHAPE the knee
        shape = P.pdShape[d];
        timbre = P.pdBase[d];
    } else {
        shape = kd == kTri ? 0.0f : (kd == kSaw ? 1.0f / 3.0f : 2.0f / 3.0f);
    }
    // CATHODE's unison where PRISM has no stack: on a sine (ADDITIVE, PD), or on osc 1 playing as OSC 2 under a louder osc 2
    if (P.unison > 1 && P.uniDetune > 0.0f && !stack && model != pr::kSupersaw && !(model == pr::kVa && kd == kSqr)) gaps |= kGapStack;
    if (twin && (model != pr::kSupersaw || stack)) {
        if (P.sync > 0.0f && d == 0) {   // osc 1 restarted by osc 2: osc 2 is the master; the slave sits 2^(2 MORPH) above it
            if (model == pr::kVa) { morph = std::max(0.0f, std::min(1.0f, dSemis / 24.0f)); pitch = P.semis[o]; }
        } else if (fabsf(dSemis) < 0.6f && model == pr::kVa && ko == kd) {
            // TIMBRE: the pair 3 + 45 t^2 cents apart, half each way (Prism.cpp setBlock: dn = 2^(-cents/2400), up = 1/dn); the rule once
            // read that as each way and set half the spread
            const float cents = fabsf(dSemis) * 100.0f;
            timbre = cents <= 3.0f ? 0.05f : sqrtf(std::min(1.0f, (cents - 3.0f) / 45.0f));
            // the twin sits either side of TUNE, CATHODE's pair either side of their mean (-8/+8 cents is TUNE 0, not the louder's -8):
            // off centre, the note-40 period drifts against the 256-sample envelope window and the frames swing 3-7 dB (Pop Saw Chords C -> B)
            pitch = 0.5f * (P.semis[d] + P.semis[o]);
        } else if ((model != pr::kSupersaw || stack) && ko != kBank) {   // OSC 2: its own shape, interval and level (beside any model but SUPERSAW's own spread)
            // CATHODE's saw rises, PRISM's falls (its other shapes match): with one saw in the pair, OSC 2 plays inverted
            const float o2sign = (kd == kSaw) != (ko == kSaw) ? -1.0f : 1.0f;
            v[pr::O2_LEVEL] = (int16_t)clampTo(pr::O2_LEVEL, o2sign * permille(P.level[o] / std::max(P.level[d], 0.05f)));
            v[pr::O2_SHAPE] = (int16_t)(ko == kSine ? -1000 : ko == kTri ? 0 : (ko == kSaw ? 333 : 667));   // -1000: a pure sine
            v[pr::O2_TUNE] = (int16_t)clampTo(pr::O2_TUNE, -10.0f * dSemis);
            v[pr::O2_FINE] = (int16_t)clampTo(pr::O2_FINE, -100.0f * dSemis - 10.0f * v[pr::O2_TUNE]);   // the cents O2 TUNE's tenths round off (+7.06 plays 7.1, so a fifth beats twice as fast)
            if (P.sync > 0.0f && model != pr::kVa) gaps |= kGapOsc2;
        } else if (ko == kBank && model != pr::kVa && (model != pr::kSupersaw || stack)) {   // O2 BANK: CATHODE's second bank (inverted beside a saw, as above)
            v[pr::O2_LEVEL] = (int16_t)clampTo(pr::O2_LEVEL, (kd == kSaw ? -1.0f : 1.0f) * permille(P.level[o] / std::max(P.level[d], 0.05f)));
            v[pr::O2_SHAPE] = (int16_t)clampTo(pr::O2_SHAPE, permille(P.pos[o]));
            v[pr::O2_TUNE] = (int16_t)clampTo(pr::O2_TUNE, -10.0f * dSemis);
            v[pr::O2_BANK] = (int16_t)clampTo(pr::O2_BANK, (float)P.bank[o]);
            v[pr::O2_FINE] = (int16_t)clampTo(pr::O2_FINE, std::round(-100.0f * dSemis - 10.0f * (float)v[pr::O2_TUNE]));   // the cents O2 TUNE rounds off
            if (!gBanks || !gBanks->has(P.bank[o])) gaps |= kGapBank;
            if (P.sync > 0.0f) gaps |= kGapOsc2;
        } else gaps |= kGapOsc2;
    }
    if (P.ring > 0.0f) {   // RING on OSC 2 of its own (VA's without sync); else the ring is lost
        if (v[pr::O2_LEVEL] != 0 && !(model == pr::kVa && P.sync > 0.0f)) v[pr::RING] = (int16_t)clampTo(pr::RING, permille(P.ring));
        else gaps |= kGapRing;
    }
    v[pr::MODEL] = (int16_t)model;
    v[pr::BANK] = (int16_t)clampTo(pr::BANK, (float)bank);
    v[pr::STACK] = (int16_t)stack;
    v[pr::SHAPE] = (int16_t)clampTo(pr::SHAPE, permille(shape));
    v[pr::TIMBRE] = (int16_t)clampTo(pr::TIMBRE, permille(timbre));
    v[pr::MORPH] = (int16_t)clampTo(pr::MORPH, permille(morph));
    v[pr::TUNE] = (int16_t)clampTo(pr::TUNE, 600.0f + 10.0f * pitch);
    v[pr::FINE] = (int16_t)clampTo(pr::FINE, std::round(100.0f * pitch - 10.0f * (float)(v[pr::TUNE] - 600)));   // the cents TUNE's tenths round off
    // the sub (the lean voice's is a sine too), relative to the oscillator's level; noise likewise. PRISM scales its oscillators down
    // when it plays more than one (Prism.cpp setBlock: VA's pair by 1 / (1 + 0.6 B), SUPERSAW's saws to unit power) and adds the sub and
    // noise after that, so they follow it down; the rule once left them 4 dB hot beside a twin. Fitted over the whole library (sum of p95,
    // passes): the sub sits at the lean sub's own ratio (both sines), the noise at 1.2 times (was 1.25 and 2: 2 and 4.4 dB hot).
    float oscGain = 1.0f;
    if (model == pr::kVa) {
        const float bLev = v[pr::O2_LEVEL] != 0 ? fabsf((float)v[pr::O2_LEVEL]) * 0.001f : std::min(1.0f, std::max(0.0f, timbre * 20.0f));
        oscGain = 1.0f / (1.0f + 0.6f * bLev);
    } else if (model == pr::kSupersaw) {
        const float t = std::min(1.0f, timbre), m = std::min(1.0f, morph);
        float pw = (1.0f - 0.6f * m) * (1.0f - 0.6f * m);
        for (int pair = 1; pair <= 3; ++pair) { const float l = std::min(1.0f, std::max(0.0f, t * 3.0f - (float)(pair - 1))) * (0.5f + 0.5f * m); pw += 2.0f * l * l; }
        oscGain = 1.0f / sqrtf(pw);
    }
    const float oscLev = std::max(P.level[d], 0.05f) / oscGain;
    // PRISM's sub sits an octave under the oscillator; the lean voice's under the NOTE (SUB OCT), whatever the oscillator's octave
    v[pr::SUB] = (int16_t)clampTo(pr::SUB, permille(P.subLevel / oscLev * kx("PT_SUB")));
    // PRISM's saw falls where CATHODE's rises, so beside a leading saw the sub turns over too (SUB INV):
    // where the sub meets an oscillator's harmonic the two add in one engine and cancel in the other (Ribbon Poly 18 dB)
    if (P.subLevel > 0.0f && kd == kSaw && (model == pr::kVa || model == pr::kSupersaw)) v[pr::SUB_INV] = 1;
    if (P.subLevel > 0.0f) {   // SUB OCT: octaves under the oscillator less one; the lean sub sits 12 SUB OCT under the note
        const float rel = (12.0f * (float)P.subOct - pitch) / 12.0f, so = -1.0f - rel;
        v[pr::SUB_OCT] = (int16_t)clampTo(pr::SUB_OCT, so);
        const float rest = -12.0f * (so - (float)v[pr::SUB_OCT]);   // SUB TUNE: the semitones SUB OCT can't hold (the ratio is 2^(-1 - SUB OCT + tune / 12))
        v[pr::SUB_TUNE] = (int16_t)clampTo(pr::SUB_TUNE, 10.0f * rest);
        if (fabsf(rest) > 24.04f) gaps |= kGapSubPitch;
    }
    v[pr::NOISE] = (int16_t)clampTo(pr::NOISE, permille(P.noise / (noiseOnly ? 1.0f : oscLev) * 1.2f * kx("PT_NOISE")));
    // a noise or sub louder than SUB and NOISE hold beside the oscillators: OSC LEVEL brings those down instead (the trim makes it up)
    const float over = std::max(P.noise / oscLev * 1.2f * kx("PT_NOISE"), P.subLevel / oscLev * kx("PT_SUB"));
    if (!noiseOnly && over > 1.0f && kx("PT_OVER", 1) > 0) {
        v[pr::OSC_LEVEL] = (int16_t)clampTo(pr::OSC_LEVEL, -200.0f * log10f(over));
        v[pr::SUB] = (int16_t)clampTo(pr::SUB, permille(P.subLevel / oscLev * kx("PT_SUB") / over));
        v[pr::NOISE] = (int16_t)clampTo(pr::NOISE, permille(P.noise / oscLev * 1.2f * kx("PT_NOISE") / over));
    }
    if (noiseOnly) {
        v[pr::OSC_LEVEL] = -600;
        v[pr::SUB] = (int16_t)clampTo(pr::SUB, permille(P.subLevel * kx("PT_SUB")));
    }
    v[pr::VEL_TIMB] = 0;
    // the filter
    const bool ladder = P.model == lean::M_LADDER || P.model == lean::M_ACID || P.model == lean::M_CLASSIC;
    const bool acid = P.model == lean::M_ACID;   // PRISM's ACID is CATHODE's: three poles a sixth under the cutoff, twice the feedback
    const bool soviet = P.model == lean::M_SOVIET;   // CATHODE's SOVIET is its SVF low-pass with its own Q curve
    v[pr::FTYPE] = (int16_t)(acid ? pr::kAcid : P.model == lean::M_CLASSIC ? pr::kClassic : soviet ? pr::kLp : ladder ? pr::kLadder : (P.model == lean::M_BP ? pr::kBp : (P.model == lean::M_HP ? pr::kHp : pr::kLp)));
    // HI CUT: CATHODE's tables carry nothing past about sr/4 (LeanDsp.h kMipGuard), where PRISM's oscillators run on; a band-pass or a
    // high-pass lets that top through, a low-pass mostly doesn't (and the cut costs 0.15 u), so only those get it
    // an open low-pass (4 kHz and up) lets the top through as well; CLASSIC's stage clips make their own top, and read closer without
    const bool openLp = P.cutoff >= kx("PT_HC_OPEN", 4000.0f) && P.model != lean::M_CLASSIC;
    if (v[pr::FTYPE] == pr::kBp || v[pr::FTYPE] == pr::kHp || openLp || kx("PT_HC_ALL", 0) > 0) v[pr::HI_CUT] = (int16_t)clampTo(pr::HI_CUT, kx("PT_HC", 9500.0f));
    if (P.model == lean::M_NOTCH) gaps |= kGapNotch;
    // PRISM tracks the oscillator's pitch (TUNE included), the lean voice the note's: take TUNE's share back off the cutoff
    const float cutOct = log2f(P.cutoff) - 0.8f * P.keyTrack * pitch / 12.0f;
    v[pr::CUTOFF] = (int16_t)clampTo(pr::CUTOFF, (cutOct - 4.321928f) / 9.965784f * 1000.0f);
    const float q = std::max(0.5f, std::min(20.0f, P.q));
    const float r01 = (2.0f - 1.0f / q) / 1.95f;   // reso01, as the lean voice's ladder family reads Q
    v[pr::RESO] = (int16_t)clampTo(pr::RESO, permille(soviet ? (2.0f - (2.0f * (1.0f - r01) + 0.02f * r01)) / 1.96f   // PRISM's SVF k = 2 - 1.96 RESO
                                                     : ladder ? r01 : (2.0f - 1.0f / q) / 1.96f));
    v[pr::FENV] = (int16_t)clampTo(pr::FENV, P.envAmt * 4.0f / 7.0f * 1000.0f);   // matrix units are 4 octaves; F ENV 1000 is 7
    v[pr::FDECAY] = (int16_t)clampTo(pr::FDECAY, P.decMs * 0.8f + 20.0f);           // the lean voice's Env2 falls 60 dB over this
    v[pr::KEYTRK] = (int16_t)clampTo(pr::KEYTRK, permille(0.8f * P.keyTrack));     // 4 octaves over 5 octaves of pitch
    v[pr::DRIVE] = (int16_t)clampTo(pr::DRIVE, permille(P.drive));
    v[pr::CLIP] = (int16_t)clampTo(pr::CLIP, permille(P.clip));   // CATHODE's GRIT CLIP: the same stage, after the envelope
    v[pr::VEL_CUT] = 0;
    if (P.f2on) {   // FILTER 2: CATHODE's second filter as PRISM's SVF; its cutoff follows filter 1's (lean cutoff2 x cutMod / cutoff x own2)
        const int m2 = P.model2;
        if (m2 == lean::M_NOTCH) gaps |= kGapFilter2;
        else {
            const bool lad2 = m2 == lean::M_LADDER || m2 == lean::M_ACID || m2 == lean::M_CLASSIC;
            v[pr::F2_TYPE] = (int16_t)(m2 == lean::M_BP ? 2 : m2 == lean::M_HP ? 3 : lad2 ? 4 : 1);   // the ladders as LP24, SOVIET as the low-pass
            const float off = log2f(P.cutoff2 / P.cutoff) - 0.8f * P.keyTrack2 * pitch / 12.0f;   // TUNE's share of its own key track back off
            v[pr::F2_CUT] = (int16_t)clampTo(pr::F2_CUT, 120.0f * off);
            const float q2 = std::max(0.5f, std::min(20.0f, P.q2));
            v[pr::F2_RESO] = (int16_t)clampTo(pr::F2_RESO, permille((2.0f - 1.0f / q2) / 1.96f));
            v[pr::F2_ROUTE] = (int16_t)(P.f2route == 1);
            v[pr::F2_BAL] = (int16_t)clampTo(pr::F2_BAL, permille(P.f2route == 1 ? P.balance : 0.0f));
            v[pr::F2_ENV] = (int16_t)clampTo(pr::F2_ENV, P.envAmt2 * 4.0f / 7.0f * 1000.0f);
            v[pr::F2_KEYT] = (int16_t)clampTo(pr::F2_KEYT, permille(0.8f * P.keyTrack2));
        }
    }
    if (P.hpf > 0.0f) v[pr::LOW_CUT] = (int16_t)clampTo(pr::LOW_CUT, P.hpf);   // the lean voice's is a 12 dB SVF high-pass too
    if (P.gritOn) {   // the converter and its character carry over 1:1 (engines/PrismGrit.h)
        v[pr::BITS] = (int16_t)clampTo(pr::BITS, std::round(P.gritBits));
        v[pr::RATE] = (int16_t)clampTo(pr::RATE, std::round(P.gritRate * 0.01f));
        v[pr::GRIT_MIX] = (int16_t)clampTo(pr::GRIT_MIX, permille(P.gritMix));
        v[pr::COMPAND] = (int16_t)clampTo(pr::COMPAND, permille(P.gritCompand));
        v[pr::DRIFT] = (int16_t)clampTo(pr::DRIFT, permille(P.gritDrift));
        v[pr::LOOP_ERR] = (int16_t)clampTo(pr::LOOP_ERR, permille(P.gritLoopErr));
        v[pr::WOW] = (int16_t)clampTo(pr::WOW, permille(P.gritWow));
        // a converter below the voice's rate folds everything over its half-rate down into the band: CATHODE's tables carry nothing past
        // about sr/4, PRISM's oscillators run on, so the fold brings back a top CATHODE never had (Sampler Drift n64: +6..13 dB under 1 kHz)
        if (P.gritRate < 44000.0f && P.gritMix > 0.0f) v[pr::HI_CUT] = (int16_t)clampTo(pr::HI_CUT, kx("PT_HC", 9500.0f));
    }
    // the amplitude envelope (both fall 60 dB over DECAY and RELEASE)
    v[pr::ATTACK] = (int16_t)clampTo(pr::ATTACK, P.atkMs);   // the lean attack is an RC curve toward 1.3, as ATK CURVE RC
    v[pr::ATK_CURVE] = 1;
    v[pr::GATE] = 1;   // CATHODE releases at gate-off even at SUSTAIN 0
    v[pr::DECAY] = (int16_t)clampTo(pr::DECAY, P.decMs);
    v[pr::SUSTAIN] = (int16_t)clampTo(pr::SUSTAIN, permille(P.sustain));
    v[pr::RELEASE] = (int16_t)clampTo(pr::RELEASE, P.relMs);
    // the LFO: lean dest 0 cutoff (1 octave at full), 1 pitch (about 1 semitone at full), 2 level, 3 PD/position
    v[pr::LFO_RATE] = (int16_t)clampTo(pr::LFO_RATE, P.lfoRate * 100.0f);
    v[pr::LFO_FREE] = 1;   // the lean LFO runs on the lane's clock
    v[pr::LFO_SHAPE] = (int16_t)(P.lfoShape == 0 ? pr::kSine : (P.lfoShape == 1 ? pr::kTri : (P.lfoShape == 2 ? pr::kSaw : pr::kSquare)));
    float depth = 0;
    switch (P.lfoDest) {
        case 0: v[pr::LFO_DEST] = pr::kToCutoff; depth = P.lfoDepth / 3.0f; break;            // PRISM: 3 octaves at full
        case 1: v[pr::LFO_DEST] = pr::kToPitch; depth = 0.3f * P.lfoDepth; break;             // PRISM: 2 semitones at full
        case 2: v[pr::LFO_DEST] = pr::kToLevel; depth = P.lfoDepth; break;   // both: 1 + depth/2 at the top
        default:
            v[pr::LFO_DEST] = model == pr::kWavetable || model == pr::kPd ? pr::kToTimbre : pr::kToMorph;
            depth = model == pr::kPd || model == pr::kWavetable ? 2.0f * P.lfoDepth : P.lfoDepth;   // PRISM's TIMBRE moves 0.5 x the LFO, CATHODE's PD amount and table position the whole
            break;
    }
    // ENV TIMB: CATHODE's ENV > PD moves the PD amount (and a table's position) with the filter envelope, as PRISM's TIMBRE
    if ((model == pr::kPd || model == pr::kWavetable) && P.env2Pd > 0.0f) v[pr::ENV_TIMB] = (int16_t)clampTo(pr::ENV_TIMB, permille(P.env2Pd * kx("PT_ENV_TIMB", 1.0f)));
    v[pr::LFO_DEPTH] = (int16_t)clampTo(pr::LFO_DEPTH, permille(depth));
    return gaps;
}

const char* const kKindNames[] = {"SIN", "TRI", "SAW", "SQR", "BANK"};
const char* const kFilterNames[] = {"LP", "BP", "HP", "NOTCH", "LADDER", "ACID", "SOVIET", "CLASSIC"};
std::string describe(const lean::Params& P) {
    std::string s;
    for (int i = 0; i < 2; ++i) {
        if (P.level[i] < 0.02f) continue;
        if (!s.empty()) s += "+";
        s += kKindNames[kindOf(P, i)];
        const float st = P.semis[i];
        if (fabsf(st) >= 0.5f) { char b[16]; snprintf(b, sizeof b, "%+d", (int)lroundf(st)); s += b; }
    }
    if (s.empty()) s = "NOISE";
    if (P.unison > 1) s += " x" + std::to_string(P.unison);
    return s + " " + kFilterNames[P.model & 7];
}

void writeWav(const std::string& path, const std::vector<float>& x, float gain) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t n = (uint32_t)x.size(), bytes = n * 2, rate = (uint32_t)kSr, brate = rate * 2;
    const uint16_t fmt = 1, ch = 1, align = 2, bits = 16;
    const uint32_t riff = 36 + bytes, fmtLen = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmtLen, 4, 1, f);
    fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&brate, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
    for (float v : x) { const float c = fmaxf(-1.0f, fminf(1.0f, v * gain)); const int16_t q = (int16_t)lrintf(c * 32767.0f); fwrite(&q, 2, 1, f); }
    fclose(f);
}

struct Trial {
    int16_t v[pr::kParams];
    bool twin = false; int16_t v2[pr::kParams]; float mix2 = 0;   // a second PRISM voice summed in (what an OSC 2 INTERVAL would give)
    Score s[2]; float trimDb; float cost;
};

// The osc2-interval presets: the second oscillator played as a second PRISM voice at its own pitch and shape, the same filter and envelopes.
// An estimate of what PRISM would reach with a second oscillator at an interval (the filters run apart, so it is not exact).
void makeTwin(const lean::Params& P, Trial& t) {
    const int d = P.level[1] > P.level[0] ? 1 : 0, o = 1 - d;
    memcpy(t.v2, t.v, sizeof t.v2);
    const Kind ko = kindOf(P, o);
    if (ko != kBank && t.v[pr::MODEL] != pr::kSupersaw) {
        t.v2[pr::MODEL] = ko == kSine ? pr::kFold : pr::kVa;
        t.v2[pr::SHAPE] = ko == kSine || ko == kTri ? 0 : (ko == kSaw ? 333 : 667);
        t.v2[pr::TIMBRE] = 0; t.v2[pr::MORPH] = 0;
    }
    t.v2[pr::SUB] = 0; t.v2[pr::NOISE] = 0;
    t.v2[pr::TUNE] = (int16_t)clampTo(pr::TUNE, 600.0f + 10.0f * P.semis[o]);
    t.mix2 = P.level[o] / std::max(P.level[d], 0.05f);
    t.twin = true;
}

float costOf(const Score s[2]) {   // what --search minimises: the grade's four numbers, each over its B limit
    float c = 0;
    for (int n = 0; n < 2; ++n) c += fabsf(s[n].level) / 2.5f + s[n].envWorst / 5.0f + s[n].specMean / 3.0f + s[n].specP95 / 8.0f;
    return c;
}

void judge(const std::vector<float> ref[2], Trial& t) {
    std::vector<float> y[2];
    double er = 0, ey = 0;
    for (int n = 0; n < 2; ++n) {
        y[n] = render(pr::kDesc, t.v, kNotes[n]);
        if (t.twin) { const std::vector<float> y2 = render(pr::kDesc, t.v2, kNotes[n]); for (size_t i = 0; i < y2.size(); ++i) y[n][i] += t.mix2 * y2[i]; }
        er += energy(ref[n]); ey += energy(y[n]);
    }
    const float g = ey > 0 ? (float)sqrt(er / ey) : 1.0f;
    t.trimDb = 20.0f * log10f(g);
    for (int n = 0; n < 2; ++n) {
        for (float& x : y[n]) x *= g;
        t.s[n] = grade(ref[n], y[n]);
    }
    t.cost = costOf(t.s);
}

}  // namespace

int main(int argc, char** argv) {
    bool search = false, library = false, factory = false;
    int only = -1;
    const char* wavDir = nullptr;
    const char* migrateDir = nullptr;
    std::vector<std::string> srcDirs;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--search")) search = true;
        else if (!strcmp(argv[i], "--library")) library = true;
        else if (!strcmp(argv[i], "--factory")) factory = true;
        else if (!strcmp(argv[i], "--only") && i + 1 < argc) only = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wavDir = argv[++i];
        else if (!strcmp(argv[i], "--migrate") && i + 1 < argc) migrateDir = argv[++i];
        else if (!strcmp(argv[i], "--src") && i + 1 < argc) srcDirs.push_back(argv[++i]);
    }
    shippedPresets();
    {
        const char* bp = getenv("DBOY_BANKS");
        gPack.f = fopen(bp ? bp : DBOY_BANKS_PATH, "rb");
        if (gPack.f) {
            fseek(gPack.f, 0, SEEK_END);
            gPack.n = (uint32_t)ftell(gPack.f);
            gBanks = new audio::WaveBanks;
            if (gBanks->attach(&gPack) == 0) { delete gBanks; gBanks = nullptr; }
        }
        if (!gBanks) fprintf(stderr, "no card banks (%s): PRISM plays its built-in tables\n", bp ? bp : DBOY_BANKS_PATH);
    }
    gTables = new audio::SharedTables;
    gTables->build();
    const char* wd = getenv("DBOY_WTP_DIR");
    gFiles.dir = wd ? wd : DBOY_WTP_DIR;
    static std::vector<nemesis::dsp::Real> arena(audio::WaveStore::slotSamples() * 2);
    static std::vector<int16_t> staging(audio::WaveStore::slotSamples());
    gStore.init(arena.data(), 2, staging.data(), gTables, &gFiles);
    for (int b = 0; b < app::kWaveBanks; ++b) {   // the banks whose file is there
        char n[64];
        snprintf(n, sizeof n, "/wt%03d.wtp", b);
        FILE* t = fopen((gFiles.dir + n).c_str(), "rb");
        app::waveSet().present[b] = t != nullptr;
        if (t) fclose(t);
    }

    if (library) {   // PRISM's own presets (content/prism): does each sound, do the levels sit together, what does a voice cost
        printf("id\tname\trole\tnote\trms_db\tpeak_db\tcost_u\n");
        int bad = 0;
        for (int k = 0; k < app::presetCount(); ++k) {
            const int id = app::presetIdAt(k);
            if (app::presetEngine(id) != core::unit::Prism || !app::presetLoad(id)) continue;
            int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
            if (!app::applyPresetSound(core::unit::Prism, v, colour, id)) { ++bad; continue; }
            alignas(16) unsigned char patch[cap::kPatchBytes];
            engines::HitCtx ctx{kSr, gTables, nullptr, nullptr};
            pr::kDesc.compile(v, ctx, patch);
            const float cost = pr::kDesc.cost(patch);
            for (int note : {36, 48, 60, 72}) {
                const std::vector<float> y = render(pr::kDesc, v, note);
                float peak = 0;
                for (float x : y) peak = fmaxf(peak, fabsf(x));
                const double rms = sqrt(energy(y) / (double)y.size());
                printf("%d\t%s\t%s\t%d\t%.1f\t%.1f\t%.2f\n", id, app::presetName(id), app::roleDesc((uint8_t)app::presetRole(id)).name, note,
                       20.0 * log10(rms + 1e-12), 20.0 * log10(peak + 1e-12), cost);
                if (!(peak > 1e-3f) || peak > 1.5f) ++bad;
                if (wavDir && note == 48) {
                    char name[96];
                    snprintf(name, sizeof name, "/prism-%03d-%s.wav", id, app::presetName(id));
                    for (char* c = name + 1; *c; ++c) if (*c == ' ') *c = '_';
                    writeWav(std::string(wavDir) + name, y, 0.891f / fmaxf(peak, 1e-6f));
                }
            }
        }
        fprintf(stderr, "%d out of bounds (silent, or a peak over +3.5 dBFS)\n", bad);
        return bad ? 1 : 0;
    }
    static_assert(engines::cathode::kParams <= cap::kSoundParams, "CATHODE's values fit a Sound");
    int count[4][3] = {}, presets = 0;
    uint32_t gapCount[kGapCount] = {};
    printf("id\tname\tcathode\tnote\tmodel\trule\trule_1win\tlevel\tenv\tspec_mean\tspec_p95\ttrim_db\ttwin\ttwin_env\ttwin_spec%s\tgaps\tprism_values\n", search ? "\tsearched\tbest_model" : "");
    struct Item { int id; std::string name; int16_t cv[cap::kSoundParams]; int b[2]; std::string src, file; app::PresetRecord rec; std::vector<std::pair<int, int>> locks; };
    std::vector<Item> items;
    auto addFactory = [&]() {   // every CATHODE lane the firmware builds itself
        struct Src { const char* name; void (*make)(app::Project&); };
        const Src srcs[] = {{"NEW", app::makeNewProject}, {"F1 DEMO", [](app::Project& p) { app::makeFactoryProject(0, p); }},
                            {"F2 TECHNO", [](app::Project& p) { app::makeFactoryProject(1, p); }}, {"F3 MASCHINE", [](app::Project& p) { app::makeFactoryProject(2, p); }},
                            {"DEMO SET", app::makeDemo}, {"DEMO V0", app::makeDemoV0}, {"STRESS", app::makeStressProject}, {"EXACT", app::makeExactScene}};
        static app::Project pj;
        for (int pi = 0; pi < (int)(sizeof srcs / sizeof srcs[0]); ++pi) {
            srcs[pi].make(pj);
            for (int l = 0; l < app::kLanes; ++l) {
                const app::Sound& so = pj.sounds[l];
                if (so.engine != core::unit::Cathode) continue;
                Item it{pi * 100 + l, std::string(srcs[pi].name) + " L" + std::to_string(l + 1), {}, {-1, -1}, "factory", "", {}, {}};
                memcpy(it.cv, so.params, sizeof it.cv);
                for (const app::Ground& g : pj.grounds)   // the lane's CATHODE value locks, each (key, value) once: tools/factory_prism.py maps them
                    for (int k = 0; k < g.nLocks; ++k) {
                        const app::StepLock& lk = g.locks[k];
                        if (lk.pos / cap::kMaxSteps != l || lk.key >= engines::cathode::kParams) continue;
                        const std::pair<int, int> kv{lk.key, lk.value};
                        if (std::find(it.locks.begin(), it.locks.end(), kv) == it.locks.end()) it.locks.push_back(kv);
                    }
                for (int o = 0; o < 2; ++o) {   // OSC1/OSC2 WAVE past the basic shapes is a bank
                    const int w = so.params[o * app::kParamsPerPage];
                    if (w >= app::kBasicWaves) it.b[o] = app::waveBankOf(w);
                }
                items.push_back(it);
            }
        }
    };
    FILE* rep = nullptr;
    FILE* lockRep = nullptr;   // --migrate: factory_locks.tsv, each factory lane's CATHODE locks as PRISM locks
    if (migrateDir) {   // the card folders, read as the firmware reads them; then the built-in presets and the factory lanes
        for (const std::string& dir : srcDirs) {
            const std::string base = dir.substr(dir.find_last_of('/') + 1);
            std::vector<std::string> names;
            if (DIR* d = opendir(dir.c_str())) {
                while (dirent* e = readdir(d)) {
                    const size_t n = strlen(e->d_name);
                    if (n > 4 && !strcasecmp(e->d_name + n - 4, ".PRS")) names.push_back(e->d_name);
                }
                closedir(d);
            }
            std::sort(names.begin(), names.end());
            for (const std::string& n : names) {
                FILE* f = fopen((dir + "/" + n).c_str(), "rb");
                uint8_t buf[app::kPresetMaxBytes + 1];
                const size_t got = f ? fread(buf, 1, sizeof buf, f) : 0;
                if (f) fclose(f);
                Item it{0, "", {}, {-1, -1}, base, n, {}};
                if (app::parsePresetFile(buf, got, it.rec) != app::PresetParse::Ok) { fprintf(stderr, "%s/%s: not a preset\n", dir.c_str(), n.c_str()); continue; }
                if (it.rec.engine != core::unit::Cathode) continue;
                it.id = it.rec.id;
                it.name = it.rec.name;
                memcpy(it.cv, it.rec.v, sizeof it.cv);
                for (int o = 0; o < 2; ++o) it.b[o] = it.rec.bank[o] == 255 ? -1 : it.rec.bank[o];
                items.push_back(it);
            }
        }
        for (int k = 0; k < app::presetCount(); ++k) {   // CATHODE's built-in presets (0..2): firmware tables, so values in the report only
            const int id = app::presetIdAt(k);
            if (id >= app::kPresetIdMin || app::presetEngine(id) != core::unit::Cathode || !app::presetLoad(id)) continue;
            Item it{id, app::presetName(id), {}, {-1, -1}, "builtin", "", {}};
            app::defaultSynthPages(reinterpret_cast<int16_t(*)[app::kParamsPerPage]>(it.cv));   // a built-in preset sets a few values over the defaults
            int16_t colour[cap::kColourParams] = {};
            if (!app::applyPresetSound(core::unit::Cathode, it.cv, colour, id)) continue;
            app::presetBanks(id, it.b);
            items.push_back(it);
        }
        addFactory();
        rep = fopen((std::string(migrateDir) + "/report.tsv").c_str(), "w");
        if (!rep) { fprintf(stderr, "can't write %s/report.tsv\n", migrateDir); return 1; }
        lockRep = fopen((std::string(migrateDir) + "/factory_locks.tsv").c_str(), "w");
        if (!lockRep) { fprintf(stderr, "can't write %s/factory_locks.tsv\n", migrateDir); return 1; }
        fprintf(lockRep, "id\tcathode_key\tcathode_value\tprism_key\tprism_value\n");
        fprintf(rep, "source\tid\tname\tcathode\tpass\tgrade_40\tgrade_64\tstrict_40\tstrict_64\twide_40\twide_64\ttrim_db\tlevel\treason\tgaps\tprism_values\n");
    } else if (factory) addFactory();
    else {
        for (int k = 0; k < app::presetCount(); ++k) {
            const int id = app::presetIdAt(k);
            if (app::presetEngine(id) != core::unit::Cathode || (only >= 0 && id != only)) continue;
            if (!app::presetLoad(id)) continue;
            Item it{id, app::presetName(id), {}, {-1, -1}, "", "", {}};
            if (id < app::kPresetIdMin) app::defaultSynthPages(reinterpret_cast<int16_t(*)[app::kParamsPerPage]>(it.cv));   // a built-in sets a few values over the defaults
            int16_t colour[cap::kColourParams] = {};
            if (!app::applyPresetSound(core::unit::Cathode, it.cv, colour, id)) continue;
            app::presetBanks(id, it.b);
            items.push_back(it);
        }
    }
    if (only >= 0) items.erase(std::remove_if(items.begin(), items.end(), [&](const Item& it) { return it.id != only; }), items.end());
    for (Item& it : items) {
        const int id = it.id;
        const char* const itemName = it.name.c_str();
        if (const char* set = getenv("PT_CSET"))   // diagnostic: PT_CSET="43=0" overrides CATHODE values (page * 8 + knob: 43 GRIT DRIFT) before both renders
            for (const char* c = set; *c;) {
                char* e;
                const long i = strtol(c, &e, 10);
                if (*e != '=') break;
                const long x = strtol(e + 1, &e, 10);
                if (i >= 0 && i < engines::cathode::kParams) it.cv[i] = (int16_t)x;
                c = *e == ',' ? e + 1 : e;
            }
        const int16_t* const cv = it.cv;
        const bool banksOk = loadBanks(it.b);
        app::Sound s{};
        memcpy(s.params, cv, sizeof(int16_t) * engines::cathode::kParams);
        audio::Patch ap;
        audio::makePatch(s, nullptr, 0, 0, ap);
        lean::Params P;
        lean::makeParams(ap, *gTables, P);
        if (getenv("PT_DUMP") || getenv("PT_LEAN"))   // PT_LEAN: this line alone, for every preset
            fprintf(stderr, "lean: %s %d lev %.2f %.2f semis %.2f %.2f pos %.2f %.2f bank %d %d sine %d %d pd %d %d uni %d det %.2f ring %.2f sync %.2f sub %.2f/%d noise %.2f model %d cut %.0f q %.2f drive %.2f kt %.2f env %.2f atk %.0f dec %.0f sus %.2f rel %.0f lfo %.2f/%d/%d dep %.2f grit %d bits %.1f rate %.0f mix %.2f comp %.2f drift %.2f wow %.2f loop %.2f clip %.2f f2 %d (m %d r %d cut %.0f q %.2f kt %.2f env %.2f bal %.2f drv %.2f) hpf %.0f\n",
                    it.src.c_str(), id, P.level[0], P.level[1], P.semis[0], P.semis[1], P.pos[0], P.pos[1], P.bank[0], P.bank[1], P.sine[0], P.sine[1], P.pd[0], P.pd[1], P.unison, P.uniDetune, P.ring, P.sync, P.subLevel, P.subOct,
                    P.noise, P.model, P.cutoff, P.q, P.drive, P.keyTrack, P.envAmt, P.atkMs, P.decMs, P.sustain, P.relMs, P.lfoRate, P.lfoShape, P.lfoDest, P.lfoDepth, P.gritOn, P.gritBits, P.gritRate, P.gritMix, P.gritCompand, P.gritDrift, P.gritWow, P.gritLoopErr, P.clip, P.f2on, P.model2, P.f2route, P.cutoff2, P.q2, P.keyTrack2, P.envAmt2, P.balance, P.drive2, P.hpf);
        gWho = it.src + " " + std::to_string(id);
        Trial rule{};
        uint32_t gaps = translate(P, rule.v);
        if (lockRep)   // a lock is the same sound with one value moved: what the rules make of that, where it differs from the lane's own translation
            for (const std::pair<int, int>& kv : it.locks) {
                app::Sound sl{};
                memcpy(sl.params, cv, sizeof(int16_t) * engines::cathode::kParams);
                sl.params[kv.first] = (int16_t)kv.second;
                audio::Patch apl;
                audio::makePatch(sl, nullptr, 0, 0, apl);
                lean::Params Pl;
                lean::makeParams(apl, *gTables, Pl);
                int16_t vl[pr::kParams];
                translate(Pl, vl);
                for (int k = 0; k < pr::kParams; ++k)
                    if (vl[k] != rule.v[k]) fprintf(lockRep, "%d\t%d\t%d\t%d\t%d\n", id, kv.first, kv.second, k, vl[k]);
            }
        if (const char* set = getenv("PT_SET"))   // debugging a rule: PT_SET="4=300,14=0" overrides PRISM values after translate()
            for (const char* c = set; *c;) {
                char* e;
                const long i = strtol(c, &e, 10);
                if (*e != '=') break;
                const long x = strtol(e + 1, &e, 10);
                if (i >= 0 && i < pr::kParams) rule.v[i] = (int16_t)x;
                c = *e == ',' ? e + 1 : e;
            }
        if (!banksOk) gaps |= kGapMissingBank;
        std::vector<float> ref[2];
        for (int n = 0; n < 2; ++n) ref[n] = render(engines::cathode::kDesc, cv, kNotes[n]);
        if (energy(ref[0]) + energy(ref[1]) < 1e-9) {   // silent at these notes (a preset that needs a sequencer lock)
            if (rep) fprintf(rep, "%s\t%d\t%s\t%s\tno\t-\t-\t-\t-\t-\t-\t-\t-\tsilent at notes 40 and 64: not graded, not written\t-\t-\n", it.src.c_str(), id, itemName, describe(P).c_str());
            continue;
        }
        if (const int k = (int)kx("PT_CONTROL", 0.0f)) {   // CATHODE against itself, the lane k notes on: what its own randomness costs in the grade
            std::vector<float> again[2];
            gEarlier = k;
            for (int n = 0; n < 2; ++n) again[n] = render(engines::cathode::kDesc, cv, kNotes[n]);
            gEarlier = 0;
            const Score c0 = grade(ref[0], again[0]), c1 = grade(ref[1], again[1]);
            fprintf(stderr, "control\t%s\t%d\t%.2f\t%.2f\t%c\t%c\t%.1f\t%c\t%c\t%.1f\t%.1f %.1f %.1f\t%.1f %.1f %.1f\n", it.src.c_str(), id, P.gritOn ? P.gritDrift : 0.0f, P.gritOn ? P.gritWow : 0.0f,
                    c0.grade, c0.gradeTol, c0.envTol, c1.grade, c1.gradeTol, c1.envTol, c0.level, c0.specMean, c0.specP95, c1.level, c1.specMean, c1.specP95);
        }
        judge(ref, rule);
        Trial twin = rule;
        const bool hasTwin = (gaps & kGapOsc2) != 0;
        if (hasTwin) { makeTwin(P, twin); judge(ref, twin); }
        Trial best = rule;
        if (search) {   // the macros on a grid around the rule's pick, every model
            for (int m = 0; m < pr::kModelCount; ++m)
                for (int sh = 0; sh <= 1000; sh += 333)
                    for (int ti = 0; ti <= 1000; ti += 333)
                        for (int mo = 0; mo <= 1000; mo += 500) {
                            Trial t = rule;
                            t.v[pr::MODEL] = (int16_t)m; t.v[pr::SHAPE] = (int16_t)sh; t.v[pr::TIMBRE] = (int16_t)ti; t.v[pr::MORPH] = (int16_t)mo;
                            judge(ref, t);
                            if (t.cost < best.cost) best = t;
                        }
        }
        ++presets;
        if (wavDir) {   // A/B pairs at note 64: CATHODE, then PRISM (times the preset's gain), peak-normalised together to -1 dBFS
            const Trial& t = hasTwin ? twin : rule;
            std::vector<float> y = render(pr::kDesc, t.v, kNotes[1]);
            if (t.twin) { const std::vector<float> y2 = render(pr::kDesc, t.v2, kNotes[1]); for (size_t i = 0; i < y.size(); ++i) y[i] += t.mix2 * y2[i]; }
            const float g = powf(10.0f, t.trimDb / 20.0f);
            float peak = 1e-9f;
            for (size_t i = 0; i < y.size(); ++i) { y[i] *= g; peak = fmaxf(peak, fmaxf(fabsf(y[i]), fabsf(ref[1][i]))); }
            std::vector<float> both(ref[1]);
            both.insert(both.end(), y.begin(), y.end());
            char name[96];
            snprintf(name, sizeof name, "/%03d-%s.wav", id, itemName);
            for (char* c = name + 1; *c; ++c) if (*c == ' ') *c = '_';
            writeWav(std::string(wavDir) + name, both, 0.891f / peak);
        }
        for (int g = 0; g < kGapCount; ++g) if (gaps & (1u << g)) ++gapCount[g];
        std::string gs;
        for (int g = 0; g < kGapCount; ++g) if (gaps & (1u << g)) gs += (gs.empty() ? "" : ",") + std::string(kGapNames[g]);
        const std::string src = describe(P);
        std::string vs;
        for (int i = 0; i < pr::kParams; ++i) vs += (i ? " " : "") + std::to_string(rule.v[i]);
        if (rep) {   // the migration: the file, and its row
            const bool pass = rule.s[0].gradeTol != 'C' && rule.s[1].gradeTol != 'C';
            std::string why;
            for (int n = 0; n < 2; ++n) {   // what is over B, per note
                const Score& sc = rule.s[n];
                if (sc.gradeTol != 'C') continue;
                std::string w;
                if (fabsf(sc.level) > 2.5f) w += " level " + std::to_string((int)lroundf(sc.level)) + " dB";
                if (sc.envTol > 5.0f) w += " envelope " + std::to_string((int)lroundf(sc.envTol)) + " dB";
                if (sc.specMean > 3.0f) w += " spectrum mean " + std::to_string((int)lroundf(sc.specMean)) + " dB";
                if (sc.specP95 > 8.0f) w += " spectrum p95 " + std::to_string((int)lroundf(sc.specP95)) + " dB";
                why += (why.empty() ? "" : ";") + std::string("note ") + std::to_string(kNotes[n]) + ":" + w;
            }
            int level = 0;   // COLOUR LEVEL, tenths of a dB
            bool setLevel = false;
            if (it.src != "builtin" && it.src != "factory") {
                app::PresetRecord out = it.rec;
                const bool had = out.mask & app::PM_LEVEL;
                const int base = had ? out.colour[engines::colour::LEVEL] : 0;
                setLevel = had || fabsf(rule.trimDb) >= 0.5f;
                const int want = base + (int)lroundf(rule.trimDb * 10.0f);
                level = std::max(-600, std::min(60, want));
                const int gain = std::max(0, std::min(120, want - level));   // past COLOUR LEVEL's +6 dB: PRISM's GAIN
                if (setLevel && level + gain != want) why += std::string(why.empty() ? "" : ";") + "level trim past COLOUR LEVEL and GAIN";
                if (setLevel) { out.mask |= app::PM_LEVEL; out.colour[engines::colour::LEVEL] = (int16_t)level; }
                out.engine = core::unit::Prism;
                memset(out.v, 0, sizeof out.v);
                memcpy(out.v, rule.v, sizeof(int16_t) * pr::kParams);
                out.v[pr::GAIN] = (int16_t)gain;
                for (int b = 0; b < app::kPresetBanks; ++b) out.bank[b] = 255;
                uint8_t bytes[app::kPresetSize];
                app::encodePresetFile(out, bytes);
                const std::string dir = std::string(migrateDir) + "/" + it.src;
                mkdir(dir.c_str(), 0755);
                if (FILE* f = fopen((dir + "/" + it.file).c_str(), "wb")) { fwrite(bytes, 1, sizeof bytes, f); fclose(f); }
            }
            std::string gsr = gs.empty() ? "-" : gs;
            if (!pass && why.empty()) why = "-";
            fprintf(rep, "%s\t%d\t%s\t%s\t%s\t%c\t%c\t%c\t%c\t%c\t%c\t%.1f\t%s\t%s\t%s\t%s\n", it.src.c_str(), id, itemName, src.c_str(), pass ? "yes" : "no",
                    rule.s[0].gradeTol, rule.s[1].gradeTol, rule.s[0].grade, rule.s[1].grade, rule.s[0].gradeWide, rule.s[1].gradeWide, rule.trimDb,
                    setLevel ? std::to_string(level).c_str() : "-", pass ? "-" : why.c_str(), gsr.c_str(), vs.c_str());
            fflush(rep);
        }
        for (int n = 0; n < 2; ++n) {
            const Score& sc = rule.s[n];
            ++count[0][sc.grade - 'A'];
            ++count[3][sc.gradeTol - 'A'];
            ++count[2][(hasTwin ? twin.s[n] : sc).grade - 'A'];
            if (search) ++count[1][best.s[n].grade - 'A'];
            printf("%d\t%s\t%s\t%d\t%s\t%c\t%c\t%.2f\t%.2f\t%.2f\t%.2f\t%.1f", id, itemName, src.c_str(), kNotes[n], pr::kDesc.params[pr::MODEL].list[rule.v[pr::MODEL]], sc.grade, sc.gradeTol,
                   sc.level, sc.envWorst, sc.specMean, sc.specP95, rule.trimDb);
            if (hasTwin) printf("\t%c\t%.2f\t%.2f", twin.s[n].grade, twin.s[n].envWorst, twin.s[n].specMean);
            else printf("\t-\t-\t-");
            if (search) printf("\t%c\t%s", best.s[n].grade, pr::kDesc.params[pr::MODEL].list[best.v[pr::MODEL]]);
            printf("\t%s\t%s\n", gs.empty() ? "-" : gs.c_str(), vs.c_str());
        }
        fflush(stdout);
    }
    const int renders = count[0][0] + count[0][1] + count[0][2];
    fprintf(stderr, "%d presets, %d renders. rules: A %d, B %d, C %d (A+B %.0f%%)\n", presets, renders, count[0][0], count[0][1], count[0][2],
            renders ? 100.0 * (count[0][0] + count[0][1]) / renders : 0.0);
    fprintf(stderr, "rules, one release window let off: A %d, B %d, C %d (A+B %.0f%%)\n", count[3][0], count[3][1], count[3][2],
            renders ? 100.0 * (count[3][0] + count[3][1]) / renders : 0.0);
    fprintf(stderr, "with a second oscillator at an interval: A %d, B %d, C %d (A+B %.0f%%)\n", count[2][0], count[2][1], count[2][2],
            renders ? 100.0 * (count[2][0] + count[2][1]) / renders : 0.0);
    if (search)
        fprintf(stderr, "searched: A %d, B %d, C %d (A+B %.0f%%)\n", count[1][0], count[1][1], count[1][2],
                renders ? 100.0 * (count[1][0] + count[1][1]) / renders : 0.0);
    fprintf(stderr, "gaps (presets):");
    for (int g = 0; g < kGapCount; ++g) fprintf(stderr, " %s %u", kGapNames[g], gapCount[g]);
    fprintf(stderr, "\n");
    if (rep) fclose(rep);
    return 0;
}
