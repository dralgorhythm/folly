// COLOUR, the shared per-lane stage (engines/Colour.h).
#include "engines/Colour.h"
#include "core/Cold.h"

#include <math.h>
#include <string.h>

namespace engines {
namespace colour {

using lean::kCtl;

using core::Display;
constexpr uint8_t kLv = core::kLive;   // a performance knob (core::kLive)
const ParamDef kParamDefs[kParams] = {
    {"FILTER", -1000, 1000, 0, Display::Bipolar, kLv, nullptr}, {"RESO", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"ENV", -1000, 1000, 0, Display::Bipolar, kLv, nullptr},    {"DRIVE", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"LEVEL", -600, 60, 0, Display::TenthDb, kLv, nullptr},     {"PAN", -1000, 1000, 0, Display::Bipolar, kLv, nullptr},
    {"REVERB", 0, 1000, 0, Display::Permille, kLv, nullptr},    {"DELAY", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"ENV DECAY", 10, 2000, 200, Display::Ms, 0, nullptr},    {"BITS", 0, 1000, 0, Display::Crush, 0, nullptr},
    {"RATE", 0, 1000, 0, Display::Permille, 0, nullptr},       {"DRIFT", 0, 1000, 0, Display::Permille, 0, nullptr},
    {"DUCK", 0, 1000, 0, Display::Permille, 0, nullptr},       {"LOUD", 0, 60, 0, Display::Plain, 0, nullptr},
    {"LOW", -120, 120, 0, Display::TenthDb, 0, nullptr},       {"MID", -120, 120, 0, Display::TenthDb, 0, nullptr},
    {"HIGH", -120, 120, 0, Display::TenthDb, 0, nullptr},      {"COMP", 0, 1000, 0, Display::Permille, 0, nullptr},
    {"SLIDE", 0, 1000, 0, Display::Ms, 0, nullptr},           {"LOW FREQ", 60, 790, 220, Display::Hz, 0, nullptr},
    {"HIGH FREQ", 1200, 8000, 3200, Display::Hz, 0, nullptr}, {"LOW CUT", 20, 1000, 20, Display::Hz, 0, nullptr},
    {"TILT", -60, 60, 0, Display::TenthDb, 0, nullptr},       {"WIDTH", 0, 200, 100, Display::Plain, 0, nullptr},
};
const PageDef kPage = {"COLOUR", Group::Colour, {FILTER, RESO, ENV, ENV_DECAY, DRIVE, BITS, RATE, DRIFT}};   // (LEVEL, PAN, the EQ, the sends and DUCK are MIX's)

namespace {
inline float flush(float x) { return fabsf(x) < 1e-20f ? 0.0f : x; }
}  // namespace

namespace {
constexpr float kBitsTop = 10.0f, kBitsSpan = 8.0f;   // BITS just on, and what the whole knob takes off it
// The median loudness DRIVE added over the 82 lanes of the twelve Starters (5 s of each, K-weighted), as the gain that takes it off again.
constexpr struct { int16_t at; float cut; } kDriveCuts[] = {{0, 1.0f}, {30, 0.912f}, {60, 0.776f}, {100, 0.603f}, {150, 0.432f}, {200, 0.320f},
                                                            {250, 0.245f}, {350, 0.209f}, {500, 0.178f}, {700, 0.155f}, {1000, 0.140f}};
constexpr float kClipGain = 1.5f;   // what drive() gives the clipped signal
constexpr float driveGain(int drive) { return 1.0f + 9.0f * ((float)drive * 0.001f); }
constexpr float driveMix(int drive) { return drive >= 250 ? 1.0f : (float)drive * 0.001f * 4.0f; }   // fades the clipper in over the first quarter of the knob: no jump off zero
}  // namespace

__attribute__((optimize("Os"))) float driveCut(int drive, int loud) {   // (a turn or a lock, never a sample)
    if (drive <= 0) return 1.0f;
    if (loud > 0) {
        // The clipped signal's level is a soft knee in its own: 1.5 g under it, a ceiling over it. kKnee is fitted to 552 sounds (every preset,
        // Starter lane and demo lane, 10 places of the knob each).
        constexpr float kKnee = 0.8f, kLog2TenOver10 = 0.33219281f;
        const float g = driveGain(drive), mix = driveMix(drive), x2 = g * g * lean::fastExp2(-kLog2TenOver10 * (float)loud) * (1.0f / (kKnee * kKnee));
        return 1.0f / (1.0f - mix + mix * kClipGain * g / sqrtf(1.0f + x2));
    }
    for (size_t i = 1; i < sizeof kDriveCuts / sizeof kDriveCuts[0]; ++i) {
        const auto &a = kDriveCuts[i - 1], &b = kDriveCuts[i];
        if (drive < b.at) return a.cut + (b.cut - a.cut) * (float)(drive - a.at) / (float)(b.at - a.at);
    }
    return kDriveCuts[sizeof kDriveCuts / sizeof kDriveCuts[0] - 1].cut;
}

// The patch in groups, each from its own values: compile() runs them all, lay() only those whose values moved (a step's lock).
namespace {
constexpr uint32_t bit(Param q) { return 1u << q; }
constexpr uint32_t kFilterGroup = bit(FILTER) | bit(ENV), kGainGroup = bit(LEVEL) | bit(PAN) | bit(DRIVE) | bit(LOUD);   // (DRIVE: its cut, taken after BITS so the crusher hears the driven level)
constexpr float kLeastQ = 0.7071f;   // and RESO's whole way is four octaves up from it   // count-ok
bool filterRuns(const int16_t* v) { return filterOpen(v[FILTER]); }
uint8_t partsOf(const int16_t* v) {   // the parts these values run (Part bits): all that a lane's cost depends on
    const bool filterOn = filterRuns(v);
    return (uint8_t)((filterOn ? kFilter : 0) | (filterOn && v[ENV] != 0 ? kFilterEnv : 0) | (v[DRIVE] > 0 ? kDrive : 0) | (v[BITS] > 0 ? kBits : 0) |
                     (v[RATE] > 0 ? kRate : 0));
}
__attribute__((optimize("Os"))) void groups(const int16_t* v, float sr, uint32_t moved, Patch& p) {
    const int f = v[FILTER];
    if (moved & kFilterGroup) {
        p.mode = f < 0 ? 0 : 2;
        if (moved & bit(FILTER)) p.cutoffHz = (f < 0 ? 20000.0f : 20.0f) * lean::fastExp2(10.0f * (float)f * 0.001f);   // (no libm: a sweep asks on every block)
        p.envOct = filterRuns(v) ? 5.0f * (float)v[ENV] * 0.001f : 0.0f;
    }
    if (moved & bit(RESO)) p.q = kLeastQ * powf(2.0f, 4.0f * (float)v[RESO] * 0.001f);
    if (moved & bit(ENV_DECAY)) p.envK = expf(-6.9f * (float)kCtl / ((float)v[ENV_DECAY] * 0.001f * sr));   // per control block, -60 dB over ENV DECAY
    if (moved & bit(DRIVE)) {
        p.driveG = driveGain(v[DRIVE]);
        p.driveMix = driveMix(v[DRIVE]);
    }
    if (moved & bit(BITS)) {
        const float bits = kBitsTop - kBitsSpan * (float)v[BITS] * 0.001f;
        p.bitScale = powf(2.0f, bits - 1.0f);
        p.bitInv = 1.0f / p.bitScale;
    }
    if (moved & bit(RATE)) p.rate = powf(2.0f, -6.0f * (float)v[RATE] * 0.001f);
    p.parts = partsOf(v);
    if (moved & kGainGroup) {
        const float level = v[LEVEL] <= -600 ? 0.0f : v[LEVEL] == 0 ? 1.0f : powf(10.0f, (float)v[LEVEL] * 0.005f);   // (0 dB is exactly 1, and no libm)
        const float g = level * driveCut(v[DRIVE], v[LOUD]);
        const float pan = (float)v[PAN] * 0.001f;
        p.gainL = g * (pan > 0.0f ? 1.0f - pan : 1.0f);
        p.gainR = g * (pan < 0.0f ? 1.0f + pan : 1.0f);
    }
    p.sendReverb = (float)v[REVERB] * 0.001f;
    p.sendDelay = (float)v[DELAY] * 0.001f;
    p.drift = (float)v[DRIFT] * 0.001f;
}
}  // namespace

void compile(const int16_t* v, float sr, Patch& p) {
    memset(&p, 0, sizeof p);
    groups(v, sr, ~0u, p);
}

void lay(const int16_t* v, uint32_t moved, float sr, Patch& p) { groups(v, sr, moved, p); }

namespace {
uint8_t partsLeft(uint8_t parts, uint16_t mask) {
    return (uint8_t)(parts & ~((mask & kShedBits ? kBits : 0) | (mask & kShedRate ? kRate : 0) | (mask & kShedFilterQuality ? kFilterEnv : 0)));
}
float costOf(uint8_t parts) {   // the M7's instructions (tests/qemu/costs.cpp); under RATE the drive and the bits are worked out once a held sample
    const bool rate = parts & kRate;
    return (parts & kFilter ? 0.16f : 0.0f) + (parts & kFilterEnv ? 0.02f : 0.0f) + (parts & kDrive ? (rate ? 0.01f : 0.12f) : 0.0f) +
           (rate ? 0.06f : 0.0f) + (parts & kBits ? (rate ? 0.01f : 0.12f) : 0.0f);
}
}  // namespace

DBOY_COLD float costOf(const int16_t* v, uint16_t mask) { return costOf(partsLeft(partsOf(v), mask)); }   // (no patch made: the governor asks for every rung of every lane when a card moves them all)
float cost(const Patch& p) { return costOf(p.parts); }
void shed(Patch& p, uint16_t mask) { p.parts = partsLeft(p.parts, mask); }

void open(Patch& p) {
    if (p.parts & kFilter) return;
    p.parts |= kFilter;
    p.mode = 0;
    p.cutoffHz = 20000.0f;
}

void reset(State& s) { s = State{}; }

void hit(State& s, const Patch& p, float vel) {
    if (!(p.parts & kFilterEnv)) return;
    s.env = vel;
    s.ctl = 0;   // new coefficients on the next sample
}

namespace {
// A draw as a triangular value in -1..1: the sum of its two 16-bit halves (most hits near the centre, none past the bounds).
inline float tri(uint32_t r) { return (float)((int32_t)(r & 0xFFFFu) + (int32_t)(r >> 16) - 65535) * (1.0f / 65535.0f); }
}  // namespace

DBOY_COLD Drift drift(float amount, uint32_t rLevel, uint32_t rPitch, uint32_t rTone) {
    Drift d;
    if (amount <= 0.0f) return d;
    d.gain = lean::fastExp2(amount * kDriftDb * tri(rLevel) * (3.3219281f / 20.0f));   // dB -> gain: 2^(dB log2(10) / 20)
    d.cents = (int8_t)lean::floorInt(amount * (float)kDriftCents * tri(rPitch) + 0.5f);
    d.oct = amount * kDriftOct * tri(rTone);
    return d;
}
Drift drift(const Patch& p, uint32_t rLevel, uint32_t rPitch, uint32_t rTone) { return drift(p.drift, rLevel, rPitch, rTone); }

void hit(State& s, const Patch& p, float vel, const Drift& d) {
    hit(s, p, vel);
    if (d.gain != s.gTo || s.gLeft) {   // DRIFT 0 with the level at rest: nothing moves, so the stage is exactly as without DRIFT
        s.gTo = d.gain;
        s.gStep = (d.gain - s.g) * (1.0f / (float)kDriftRamp);
        s.gLeft = kDriftRamp;
    }
    if (d.oct != s.tone) {
        s.tone = d.oct;
        if (p.parts & kFilter) s.ctl = 0;   // the new cutoff on the next sample
    }
}

void level(State& s, float* inL, float* inR, int n) {
    if (s.g == 1.0f && !s.gLeft) return;
    int i = 0;
    for (; i < n && s.gLeft; ++i, --s.gLeft) {
        s.g += s.gStep;
        if (s.gLeft == 1) s.g = s.gTo;   // lands exactly (DRIFT back at 0 lands on 1, and the test above stops it costing)
        inL[i] *= s.g;
        if (inR) inR[i] *= s.g;
    }
    const float g = s.g;
    if (g == 1.0f) return;
    for (; i < n; ++i) { inL[i] *= g; if (inR) inR[i] *= g; }
}

namespace {
inline float drive(float x, float g, float mix) {
    return x + mix * (kClipGain * lean::softClip(g * x) - x);   // 1.5 softClip(g x): full scale stays full scale, quiet parts come up
}
inline float crush(float x, float scale, float inv) { return (float)lean::floorInt(x * scale + 0.5f) * inv; }

// Each part does its samples by itself, one side at a time: a part that is off costs nothing, and there is one copy of each (a loop for every mix of
// them was 9 KB). `x`: kCtl samples at most.
float side(lean::Svf& svf, float& held, const State& s, const Patch& p, const float* in, float* x, int m) {
    const int parts = p.parts;
    const float g = p.driveG, mix = p.driveMix, scale = p.bitScale, inv = p.bitInv;
    if (parts & kFilter) {
        lean::Svf f = svf;
        const lean::SvfCoef c = s.c;
        const int mode = p.mode;
        for (int j = 0; j < m; ++j) x[j] = f.tick(in[j], c, mode);
        svf = f;
        in = x;
    }
    float ph = s.ph;
    if (parts & kRate) {   // (what it doesn't take needs none of the rest)
        float h = held;
        const float rate = p.rate;
        for (int j = 0; j < m; ++j) {
            ph += rate;
            if (ph >= 1.0f) {
                ph -= 1.0f;
                h = in[j];
                if (parts & kDrive) h = drive(h, g, mix);
                if (parts & kBits) h = crush(h, scale, inv);
            }
            x[j] = h;
        }
        held = h;
        return ph;
    }
    if (parts & kDrive) {
        for (int j = 0; j < m; ++j) x[j] = drive(in[j], g, mix);
        in = x;
    }
    if (parts & kBits) for (int j = 0; j < m; ++j) x[j] = crush(in[j], scale, inv);
    return ph;
}
void run(State& s, const Patch& p, const float* inL, const float* inR, float* outL, float* outR, int m) {
    float x[kCtl];
    const float ph = side(s.fl, s.holdL, s, p, inL, x, m), gl = p.gainL, gr = p.gainR;
    if (inR) {
        for (int j = 0; j < m; ++j) outL[j] += x[j] * gl;
        side(s.fr, s.holdR, s, p, inR, x, m);
        for (int j = 0; j < m; ++j) outR[j] += x[j] * gr;
    } else {
        for (int j = 0; j < m; ++j) { outL[j] += x[j] * gl; outR[j] += x[j] * gr; }
        if (p.parts & kRate) s.holdR = 0.0f;
    }
    s.ph = ph;
}
}  // namespace

bool ringing(const State& s) {
    return fabsf(s.fl.ic1) > kFade || fabsf(s.fl.ic2) > kFade || fabsf(s.fr.ic1) > kFade || fabsf(s.fr.ic2) > kFade ||
           fabsf(s.holdL) > kFade || fabsf(s.holdR) > kFade;
}

void process(State& s, const Patch& p, float sr, const float* inL, const float* inR, float* outL, float* outR, int n) {
    if (!inL) {   // a silent lane: let the tail ring out, then nothing
        static const float kZero[kCtl] = {};
        for (int i = 0; i < n && ringing(s); i += kCtl) {
            const int m = n - i < kCtl ? n - i : kCtl;
            process(s, p, sr, kZero, kZero, outL + i, outR + i, m);
        }
        if (!ringing(s)) { s.fl = s.fr = lean::Svf{}; s.holdL = s.holdR = 0.0f; }
        return;
    }
    const int parts = p.parts & (kFilter | kDrive | kBits | kRate);
    if (!parts) {   // neutral but for gain and pan
        if (inR) for (int i = 0; i < n; ++i) { outL[i] += inL[i] * p.gainL; outR[i] += inR[i] * p.gainR; }
        else for (int i = 0; i < n; ++i) { const float x = inL[i]; outL[i] += x * p.gainL; outR[i] += x * p.gainR; }
        return;
    }
    int i = 0;
    while (i < n) {
        if (s.ctl <= 0) {
            if (parts & kFilter) {
                const bool env = (p.parts & kFilterEnv) != 0;
                float hz = env ? p.cutoffHz * lean::fastExp2(p.envOct * s.env) : p.cutoffHz;
                const float off = s.tone + s.sweep;   // DRIFT's tone and a mover's sweep (0: as before, bit for bit)
                if (off != 0.0f) hz = p.cutoffHz * lean::fastExp2((env ? p.envOct * s.env : 0.0f) + off);
                s.c = lean::svfCoef(hz, s.ring == 1.0f ? p.q : lean::fclamp(p.q * s.ring, kLeastQ, kLeastQ * 16.0f), sr);
                s.env *= p.envK;
                if (s.env < 1e-4f) s.env = 0.0f;
                s.fl.ic1 = flush(s.fl.ic1); s.fl.ic2 = flush(s.fl.ic2);
                s.fr.ic1 = flush(s.fr.ic1); s.fr.ic2 = flush(s.fr.ic2);
            }
            s.ctl = kCtl;
        }
        const int m = n - i < s.ctl ? n - i : s.ctl;
        run(s, p, inL + i, inR ? inR + i : nullptr, outL + i, outR + i, m);
        s.ctl -= m;
        i += m;
    }
}

bool same(const Patch& a, const Pan& pa, const Patch& b, const Pan& pb) {
    if (pa.l != pb.l || pa.r != pb.r || a.parts != b.parts) return false;
    if (!a.parts) return true;   // (the sends and DRIFT are not the stage's)
    return a.mode == b.mode && a.cutoffHz == b.cutoffHz && a.q == b.q && a.envOct == b.envOct && a.driveG == b.driveG && a.bitScale == b.bitScale && a.rate == b.rate;
}

void begin(Fade& f, State& s, const Patch& now) {
    f.old = s;
    f.left = kMove;
    if (now.parts & kFilter && (!(f.was.parts & kFilter) || f.was.mode != now.mode)) { s.fl = s.fr = lean::Svf{}; s.ctl = 0; }   // what the other filter held is no start for this one
}

void processFade(Fade& f, State& s, const Patch& p, float gain, float sr, const float* inL, const float* inR, float* outL, float* outR, int n) {
    f.was.gainL = f.pan.l * gain;
    f.was.gainR = f.pan.r * gain;
    int i = 0;
    while (i < n && f.left) {
        int m = n - i < kCtl ? n - i : kCtl;
        if (m > f.left) m = f.left;
        float al[kCtl] = {}, ar[kCtl] = {}, bl[kCtl] = {}, br[kCtl] = {};
        const float* const r = inR ? inR + i : nullptr;
        process(f.old, f.was, sr, inL + i, r, al, ar, m);
        process(s, p, sr, inL + i, r, bl, br, m);
        for (int j = 0; j < m; ++j) {
            const float w = (float)--f.left * (1.0f / (float)kMove);   // the old patch's share
            outL[i + j] += bl[j] + (al[j] - bl[j]) * w;
            outR[i + j] += br[j] + (ar[j] - br[j]) * w;
        }
        i += m;
    }
    if (i < n) process(s, p, sr, inL + i, inR ? inR + i : nullptr, outL + i, outR + i, n - i);
}

}  // namespace colour
}  // namespace engines
