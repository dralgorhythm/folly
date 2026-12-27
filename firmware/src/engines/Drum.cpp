// The Drum engine (engines/Drum.h). Written natively from public techniques (two-layer drum voices as on the Volca Drum, Simper's SVF for the
// noise filter, the lean voice's short polynomials for every per-block exp2 and sine); Plaits' drum classes were read for reference only.
#include "core/Cold.h"
#include "engines/Drum.h"

#include <math.h>
#include <string.h>

#include "engines/EngineDsp.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace drum {
namespace {

using lean::kCtl;                      // pitch and filter move every kCtl samples, ramped (tone) or stepped (noise) between
constexpr float kIdle = dsp::kTailEnd;   // an exponential envelope below this is over (-60 dB, engines/EngineDsp.h)
using dsp::kLn1e3;
using dsp::white;
using dsp::laneSeed;
using dsp::hzOfTune;
using lean::kPi;

enum Stage : uint8_t { kOff, kAttack, kDecay, kBurst };

struct LayerPatch {
    uint8_t on, src, shape, mod;
    float hz;            // pitch (tone) or cutoff (noise) before the modulator
    float bendOct;       // pitch offset in octaves at modulator value 1
    float modK;          // fall: multiplier per control block; sine: cycles per control block
    int32_t modN;        // random: control blocks per new value
    float q;
    float noiseGain;     // narrow noise is brought up toward the level of broad noise (LEVEL keeps meaning loudness as TUNE and RES move)
    float phase0;
    float level;
    int32_t attackN; float attackStep;
    int32_t decayN;  float decayK, decayStep;
    int32_t spaceN;  float burstK;
};
struct Patch {
    LayerPatch L[2];
    float sr, invSr;
    float tail;          // seconds to -60 dB at full velocity
    int32_t declickN;
    float dcA;            // the DC blocker's coefficient
};

struct Layer {
    float phase, inc, incStep;   // phase: cycles from the wave's crest, -0.5 .. 0.5 (toneBlock)
    float env; int32_t n; uint8_t stage, burst;
    float m, mPhase; int32_t mCount;
    float hz0, q0, oct;    // what control() last worked the pitch out from: a layer whose BEND has settled keeps it
    uint32_t rng;
    lean::Svf svf; lean::SvfCoef c;
    float decayK, decayStep;   // the patch's, or rescaled once by the DECAY listen
};
// All-zero bytes are an idle voice: the pool zeroes a voice once when it binds it to a lane.
struct Voice {
    Layer L[2];
    float vel, pitchMul;
    float off, offStep; int32_t offN;   // the re-strike declick: the old voice's last value, faded to 0
    float last;
    lean::OnePoleHp dc;   // 5 Hz: a sine struck from phase 0 under a decaying envelope has a net offset; this takes it out
    int32_t ctl;
    dsp::Level lv;                      // level() (W13 B)
    uint8_t active, fresh;
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "Drum patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "Drum voice over the cap");

// Per-lane noise (dsp::laneSeed). The hook for per-hit variation is here and in start(): mix ev.tick into the seed and draw small offsets for
// pitch, level and decay from it; with the option off nothing changes, so the goldens hold.

// a, d: the layer's offsets into the main and the deep parameters (0 for A, kLayerStride / kDeepStride for B)
int16_t asKnob(const int16_t* v, int i);   // v[i] as its knob could hold it (under the knobs, below)

void compileLayer(const int16_t* v, int a, int d, float sr, LayerPatch& p) {
    p.src = (uint8_t)v[a + A_SRC];
    p.shape = (uint8_t)v[a + A_SHAPE];
    p.mod = (uint8_t)v[d + A_MOD];
    p.level = (float)v[a + A_LEVEL] * 0.001f;
    p.on = p.level > 0.0f;
    p.hz = hzOfTune(v[a + A_TUNE]);
    p.bendOct = (float)v[a + A_BEND] * 0.1f / 12.0f;
    const float timeS = (float)v[a + A_TIME] * 0.001f, ctlS = (float)kCtl / sr;
    p.modK = p.mod == kFall ? expf(-ctlS / timeS) : ctlS / timeS;
    p.modN = (int32_t)(timeS / ctlS + 0.5f);
    if (p.modN < 1) p.modN = 1;
    p.q = 0.5f * powf(20.0f, (float)asKnob(v, d + A_RES) * 0.001f);   // (held: outside its range the filter never settles)
    {   // white noise in [-1, 1) has variance 1/3 over 0..sr/2; the filter keeps about its noise bandwidth of that
        const float nyq = 0.5f * sr;
        const float bw = p.src == kNoiseBp ? kPi * p.hz / (2.0f * p.q) : (p.src == kNoiseLp ? 1.1f * p.hz : nyq - p.hz);
        const float rms = sqrtf((1.0f / 3.0f) * fminf(fmaxf(bw, 1.0f), nyq) / nyq);
        // a low- or high-pass over Q 1 rings at its cutoff (gain Q there): its noise grows with RES, so it comes down by sqrt(Q) (#500; the
        // band-pass is already normalised at its peak, below)
        const float ring = p.src != kNoiseBp && p.q > 1.0f ? 1.0f / sqrtf(p.q) : 1.0f;
        p.noiseGain = fminf(fmaxf(0.3f / rms, 1.0f), 4.0f) * ring;
    }
    p.phase0 = (float)asKnob(v, d + A_PHASE) * 0.001f;   // (held: the wave is a line outside one turn)
    p.attackN = (int32_t)((float)v[a + A_ATTACK] * 1e-4f * sr + 0.5f);
    p.attackStep = p.attackN > 0 ? 1.0f / (float)p.attackN : 0.0f;
    p.decayN = (int32_t)((float)v[a + A_DECAY] * 0.001f * sr + 0.5f);
    if (p.decayN < 1) p.decayN = 1;
    p.decayK = expf(kLn1e3 / (float)p.decayN);
    p.decayStep = 1.0f / (float)p.decayN;
    p.spaceN = (int32_t)((float)v[d + A_SPACE] * 1e-4f * sr + 0.5f);
    if (p.spaceN < 1) p.spaceN = 1;
    p.burstK = expf(-3.0f / (float)p.spaceN);   // a burst falls to 5% by the next one
}

// Seconds from note-on until this layer is 60 dB under `peak`.
float layerTail(const LayerPatch& p, float peak, float sr) {
    if (!p.on) return 0.0f;
    const float pre = (float)(p.shape == kMulti ? kClapBursts * p.spaceN : p.attackN);
    const float thr = 1e-3f * peak / p.level;
    if (thr >= 1.0f) return pre / sr;
    const float dec = p.shape == kLinear ? (float)p.decayN * (1.0f - thr) : (float)p.decayN * logf(thr) / kLn1e3;
    return (pre + dec) / sr;
}

void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    P.sr = ctx.sampleRate;
    P.invSr = 1.0f / P.sr;
    compileLayer(v, 0, 0, P.sr, P.L[0]);
    compileLayer(v, kLayerStride, kDeepStride, P.sr, P.L[1]);
    const float peak = fmaxf(P.L[0].level, P.L[1].level);
    P.tail = fmaxf(layerTail(P.L[0], peak, P.sr), layerTail(P.L[1], peak, P.sr));
    P.declickN = (int32_t)(kDeclickMs * 0.001f * P.sr + 0.5f);
    P.dcA = 1.0f - expf(-2.0f * kPi * 5.0f / P.sr);
}

inline bool isNoise(uint8_t src) { return src >= kNoiseLp; }

// The modulator's next value, then the layer's pitch (tone: an increment ramped across the next control block; noise: the filter's coefficients).
void control(Layer& s, const LayerPatch& p, const Patch& P, float pitchMul, float pitchOct, float bendScale, bool first) {
    if (!first) {
        switch (p.mod) {
            case kFall: s.m *= p.modK; break;
            case kSineMod: s.mPhase += p.modK; if (s.mPhase >= 1.0f) s.mPhase -= 1.0f; s.m = lean::fastSinCycles(s.mPhase); break;
            default: if (--s.mCount <= 0) { s.m = white(s.rng); s.mCount = p.modN; } break;
        }
    }
    constexpr float kStill = 5e-6f;   // octaves: 0.006 cents
    const float hz0 = p.hz * pitchMul, oct = pitchOct + p.bendOct * bendScale * s.m;
    if (!first && hz0 == s.hz0 && p.q == s.q0 && fabsf(oct - s.oct) < kStill) { s.incStep = 0.0f; return; }
    s.hz0 = hz0; s.q0 = p.q; s.oct = oct;
    const float hz = hz0 * lean::fastExp2(oct);
    if (isNoise(p.src)) {
        s.c = lean::svfCoef(hz, p.q, P.sr);
    } else {
        const float inc = lean::fclamp(hz * P.invSr, 0.0f, 0.45f);
        if (first) { s.inc = inc; s.incStep = 0.0f; }
        else s.incStep = (inc - s.inc) * (1.0f / (float)kCtl);
    }
}

void startLayer(Layer& s, const LayerPatch& p, const Patch& P, float pitchMul, uint32_t seed) {
    s = Layer{};
    s.rng = seed;
    s.decayK = p.decayK;
    s.decayStep = p.decayStep;
    if (!p.on) { s.stage = kOff; return; }
    s.phase = p.phase0 < 0.75f ? p.phase0 - 0.25f : p.phase0 - 1.25f;
    switch (p.mod) {
        case kFall: s.m = 1.0f; break;
        case kSineMod: s.m = 0.0f; break;
        default: s.m = white(s.rng); s.mCount = p.modN; break;
    }
    control(s, p, P, pitchMul, 0.0f, 1.0f, true);
    if (p.shape == kMulti) { s.stage = kBurst; s.env = 1.0f; s.n = p.spaceN; }
    else if (p.attackN > 0) { s.stage = kAttack; s.env = 0.0f; s.n = p.attackN; }
    else { s.stage = kDecay; s.env = 1.0f; }
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    Voice& v = *static_cast<Voice*>(voice);
    const Patch& P = *static_cast<const Patch*>(patch);
    const bool restrike = v.active;
    const float last = v.last;
    const float pitchMul = ev.note >= 0 || ev.detune ? lean::fastExp2(((float)(ev.note >= 0 ? ev.note - 60 : 0) + (float)ev.detune * 0.01f) * (1.0f / 12.0f)) : 1.0f;   // detune: cents (design L22)
    for (int k = 0; k < 2; ++k) startLayer(v.L[k], P.L[k], P, pitchMul, laneSeed(ev.lane, k));
    v.vel = dsp::velGain(ev.vel);
    v.pitchMul = pitchMul;
    v.off = restrike ? last : 0.0f;
    v.offN = restrike && P.declickN > 0 ? P.declickN : 0;
    v.offStep = v.offN ? v.off / (float)v.offN : 0.0f;
    v.last = last;
    v.ctl = kCtl;
    v.lv = dsp::Level{};
    v.active = 1;
    v.fresh = 1;
}

void release(void*) {}   // one-shot: the envelopes end the hit

float level(const void* voice) { const Voice& v = *static_cast<const Voice*>(voice); return v.active ? v.lv.value(v.vel) : 0.0f; }

// The amp envelope for m samples, value then step: a run at a time, so a sample costs its stage's one line.
void envBlock(Layer& s, const LayerPatch& p, float* e, int m) {
    if (s.stage == kAttack && s.n > p.attackN) s.n = (int32_t)((1.0f - s.env) * (float)p.attackN);   // (ATTACK turned down under the hit: what is left of it, at the new rate)
    int j = 0;
    while (j < m) {
        float env = s.env;
        if (s.stage == kAttack || s.stage == kBurst) {
            const int run = s.n < 1 ? 1 : (s.n < m - j ? s.n : m - j);
            if (s.stage == kAttack) for (int k = 0; k < run; ++k) { e[j++] = env; env += p.attackStep; }
            else for (int k = 0; k < run; ++k) { e[j++] = env; env *= p.burstK; }
            if ((s.n -= run) <= 0) {
                env = 1.0f;
                if (s.stage == kBurst && ++s.burst < kClapBursts) s.n = p.spaceN; else s.stage = kDecay;
            }
        } else if (s.stage == kDecay) {
            const bool line = p.shape == kLinear;
            const float under = line ? 0.0f : kIdle;
            const int from = j;
            if (line) for (; j < m; ++j) { e[j] = env; env -= s.decayStep; }
            else for (; j < m; ++j) { e[j] = env; env *= s.decayK; }
            if (line ? env <= under : env < under) {   // it ended in here: silence from the first sample under the end
                j = from + 1;
                while (j < m && (line ? e[j] > under : e[j] >= under)) ++j;
                for (; j < m; ++j) e[j] = 0.0f;
                env = 0.0f;
                s.stage = kOff;
            }
        } else for (; j < m; ++j) e[j] = env;
        s.env = env;
    }
}

// A tone. 0.25 - |phase from the crest| is the wave's way up and down without a branch.
template <bool kSineWave>
__attribute__((noinline)) void toneBlock(Layer& s, const float* e, float g, float* buf, int m) {
    float w = s.phase, inc = s.inc;
    const float st = s.incStep;
    if (!kSineWave) g *= 4.0f;
    for (int j = 0; j < m; ++j) {
        const float x = 0.25f - fabsf(w), x2 = x * x;
        // (lean::fastSinCycles' polynomial)
        buf[j] += g * e[j] * (kSineWave ? x * (6.28318529f + x2 * (-41.3416850f + x2 * (81.6027660f + x2 * (-76.5878660f + x2 * 39.8098860f)))) : x);
        w += inc; w -= (float)(w >= 0.5f); inc += st;
    }
    s.phase = w; s.inc = inc;
}

// White noise through the layer's filter (lean::Svf): one output a loop. (Out of line, as toneBlock: loops this long run as fast from cached flash, and
// renderLayer has a place in fast memory.)
template <int kMode>
__attribute__((noinline)) void noiseBlock(Layer& s, const float* e, float g, float* buf, int m) {
    const float a1 = s.c.a1, a2 = s.c.a2, a3 = s.c.a3, k = s.c.k;
    float ic1 = s.svf.ic1, ic2 = s.svf.ic2;
    uint32_t rng = s.rng;
    for (int j = 0; j < m; ++j) {
        const float x = white(rng), v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        buf[j] += g * e[j] * (kMode == kNoiseLp ? v2 : kMode == kNoiseBp ? v1 : x - k * v1 - v2);
    }
    s.svf.ic1 = ic1; s.svf.ic2 = ic2; s.rng = rng;
}

void renderLayer(Layer& s, const LayerPatch& p, float g, float* buf, int m) {
    float e[kCtl];
    envBlock(s, p, e, m);
    g *= p.level;
    switch (p.src) {
        case kSine: toneBlock<true>(s, e, g, buf, m); break;
        case kTri: toneBlock<false>(s, e, g, buf, m); break;
        case kNoiseLp: noiseBlock<kNoiseLp>(s, e, g * p.noiseGain, buf, m); break;
        case kNoiseBp: noiseBlock<kNoiseBp>(s, e, g * s.c.k * p.noiseGain, buf, m); break;   // the SVF's band output has gain Q at the cutoff: back to unity
        default: noiseBlock<kNoiseHp>(s, e, g * p.noiseGain, buf, m); break;
    }
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const float pitchOct = mod.listen[0] + mod.bend;   // PITCH: +-1 octave
    const float bendScale = 1.0f + mod.listen[3];    // BEND: 0..2 times the depth
    const float bal = mod.listen[2];                 // BALANCE: -1 A only .. +1 B only
    const float gA = bal > 0.0f ? 1.0f - bal : 1.0f, gB = bal < 0.0f ? 1.0f + bal : 1.0f;
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        if (v.fresh) {   // DECAY (per hit): the decay time times 2^listen, latched at the hit's first block
            v.fresh = 0;
            const float d = mod.listen[1];
            if (d != 0.0f)
                for (int k = 0; k < 2; ++k) {
                    const float s = lean::fastExp2(-d);
                    v.L[k].decayK = lean::fastExp2(lean::fastLog2(P.L[k].decayK) * s);
                    v.L[k].decayStep = P.L[k].decayStep * s;
                }
        }
        int i = 0;
        while (i < n) {
            if (v.ctl == 0) {
                for (int k = 0; k < 2; ++k)
                    if (v.L[k].stage != kOff) control(v.L[k], P.L[k], P, v.pitchMul, pitchOct, bendScale, false);
                v.ctl = kCtl;
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            float buf[kCtl] = {};
            if (v.L[0].stage != kOff) renderLayer(v.L[0], P.L[0], gA, buf, m);
            if (v.L[1].stage != kOff) renderLayer(v.L[1], P.L[1], gB, buf, m);
            const float vel = v.vel, dcA = P.dcA;
            float y = v.last, pk = 0.0f, z = v.dc.z;
            if (v.offN > 0 || (v.L[0].stage == kOff && v.L[1].stage == kOff)) {   // a re-strike's fade, or the end
                float off = v.off;
                int32_t offN = v.offN;
                for (int j = 0; j < m; ++j) {
                    const float x = buf[j] * vel;
                    z += dcA * (x - z);
                    y = x - z + off;
                    pk = fmaxf(pk, fabsf(y));
                    if (offN > 0) { off -= v.offStep; if (--offN == 0) off = 0.0f; }
                    if (buf[j] == 0.0f && offN == 0 && fabsf(z) < 1e-6f) z = 0.0f;   // the blocker's tail ends on a sample, not a block
                    buf[j] = y;
                    l[i + j] += y;
                }
                v.off = off; v.offN = offN;
            } else {
                for (int j = 0; j < m; ++j) {
                    const float x = buf[j] * vel;
                    z += dcA * (x - z);
                    y = x - z;
                    pk = fmaxf(pk, fabsf(y));
                    buf[j] = y;
                    l[i + j] += y;
                }
            }
            v.dc.z = z; v.last = y;
            if (r) for (int j = 0; j < m; ++j) r[i + j] += buf[j];   // a stereo caller gets the same signal (Drum is kMono)
            v.ctl -= m;
            v.lv.add(pk, m);
            i += m;
        }
        v.active = v.L[0].stage != kOff || v.L[1].stage != kOff || v.offN > 0 || v.dc.z != 0.0f;
        if (!v.active) { v.last = 0.0f; v.lv = dsp::Level{}; }
        else alive |= 1u << vi;
    }
    return alive;
}

// Voice units (1 u = one plain lean voice). Fitted to the M7's instructions (tests/qemu/costs.cpp) over a 16th: a layer costs its share of the
// time the longer one sounds (a kick's click is short).
DBOY_COLD float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    constexpr int kBoth = sizeof P.L / sizeof P.L[0];
    float len[kBoth], most = 1.0f;
    for (int i = 0; i < kBoth; ++i) {
        const LayerPatch& p = P.L[i];
        len[i] = !p.on ? 0.0f : fminf((float)(p.attackN + p.decayN + (p.shape == kMulti ? kClapBursts * p.spaceN : 0)), 0.09f * P.sr);
        most = fmaxf(most, len[i]);
    }
    float u = 0.215f;   // the voice, the mix, the DC blocker
    for (int i = 0; i < kBoth; ++i) u += (isNoise(P.L[i].src) ? 0.2f : P.L[i].src == kTri ? 0.14f : 0.25f) * len[i] / most;
    return u;
}

// Rung 0: drop the quieter layer when it is under a third of the louder (the click of a kick, the body of a clap).
void shed(void* patch, uint16_t mask) {
    Patch& P = *static_cast<Patch*>(patch);
    if (!(mask & 1u) || !P.L[0].on || !P.L[1].on) return;
    LayerPatch& q = P.L[0].level < P.L[1].level ? P.L[0] : P.L[1];
    const LayerPatch& o = &q == &P.L[0] ? P.L[1] : P.L[0];
    if (q.level < o.level * (1.0f / 3.0f)) q.on = 0;
}

float tail(const void* patch) { return static_cast<const Patch*>(patch)->tail; }

void init(void*, const HitCtx&) {}   // no arena

using core::Display;
constexpr const char* kSources[] = {"SINE", "TRI", "NOISE LP", "NOISE BP", "NOISE HP"};
constexpr const char* kShapes[]  = {"LINEAR", "EXP", "MULTI"};
constexpr const char* kMods[]    = {"FALL", "SINE", "RANDOM"};
constexpr uint8_t kLv = core::kLive;   // a performance knob (core::kLive)
constexpr ParamDef kParamDefs[kParams] = {
    {"SRC A", 0, 4, kSine, Display::List, 0, kSources},      {"TUNE A", 0, 1350, 330, Display::Pitch, kLv, nullptr},
    {"BEND A", -480, 480, 240, Display::Semis, kLv, nullptr},  {"TIME A", 1, 2000, 30, Display::Ms, kLv, nullptr},
    {"SHAPE A", 0, 2, kExp, Display::List, 0, kShapes},      {"ATTACK A", 0, 500, 0, Display::TenthMs, kLv, nullptr},
    {"DECAY A", 5, 4000, 350, Display::Ms, kLv, nullptr},      {"LEVEL A", 0, 1000, 800, Display::Permille, kLv | kLowFine, nullptr},
    {"SRC B", 0, 4, kNoiseHp, Display::List, 0, kSources},   {"TUNE B", 0, 1350, 1080, Display::Pitch, kLv, nullptr},
    {"BEND B", -480, 480, 0, Display::Semis, kLv, nullptr},    {"TIME B", 1, 2000, 30, Display::Ms, kLv, nullptr},
    {"SHAPE B", 0, 2, kExp, Display::List, 0, kShapes},      {"ATTACK B", 0, 500, 0, Display::TenthMs, kLv, nullptr},
    {"DECAY B", 5, 4000, 15, Display::Ms, kLv, nullptr},       {"LEVEL B", 0, 1000, 200, Display::Permille, kLv | kLowFine, nullptr},
    {"MOD A", 0, 2, kFall, Display::List, 0, kMods},         {"MOD B", 0, 2, kFall, Display::List, 0, kMods},
    {"RES A", 0, 1000, 200, Display::Permille, 0, nullptr},  {"RES B", 0, 1000, 200, Display::Permille, 0, nullptr},
    {"PHASE A", 0, 999, 0, Display::Cycle, 0, nullptr},      {"PHASE B", 0, 999, 0, Display::Cycle, 0, nullptr},
    {"SPACE A", 30, 200, 90, Display::TenthMs, 0, nullptr},  {"SPACE B", 30, 200, 90, Display::TenthMs, 0, nullptr},
};
int16_t asKnob(const int16_t* v, int i) { return dsp::held(kParamDefs[i], v[i]); }
constexpr PageDef kPages[] = {
    {"EXCITE", Group::Excite, {A_SRC, A_TUNE, A_BEND, A_TIME, B_SRC, B_TUNE, B_BEND, B_TIME}, 2},
    {"BODY",   Group::Body,   {A_SHAPE, A_ATTACK, A_DECAY, A_LEVEL, B_SHAPE, B_ATTACK, B_DECAY, B_LEVEL}},
    {"MORE",   Group::Excite, {A_MOD, A_RES, A_PHASE, A_SPACE, B_MOD, B_RES, B_PHASE, B_SPACE}},   // EXCITE's second face
};

const char* needs(const int16_t* v, int p) {   // a tone has nothing for RES to ring at, and only a clap has bursts to space
    const bool b = p == B_RES || p == B_SPACE;
    if (p == A_RES || p == B_RES) return v[b ? B_SRC : A_SRC] < kNoiseLp ? "NOISE" : nullptr;
    return (p == A_SPACE || p == B_SPACE) && v[b ? B_SHAPE : A_SHAPE] != kMulti ? "SHAPE MULTI" : nullptr;
}

}  // namespace

// The four presets the kernel bounds pin (tests/engines/test_drum.cpp).
//            SRC       TUNE BEND TIME SHAPE  ATK DECAY LVL | layer B ...                              | MOD A, MOD B, RES A, RES B, PH A, PH B, SP A, SP B
const Preset kPresets[] = {
    {"KICK",  {kSine,     303,  300,  28, kExp,   0,  420, 800,  kSine,     960, 120,  2, kExp,   0,   8, 250,  kFall, kFall, 200, 200,   0, 0,  90, 90}},
    {"SNARE", {kSine,     540,   70,  15, kExp,   0,  160, 400,  kNoiseBp, 1000,   0, 30, kExp,   0, 230, 850,  kFall, kFall, 200, 300,   0, 0,  90, 90}},
    {"CLAP",  {kNoiseBp,  860,    0,  30, kMulti, 0,  260, 900,  kNoiseBp,  920,   0, 30, kExp,   0,  60, 350,  kFall, kFall, 500, 400,   0, 0,  90, 90}},
    {"TOM",   {kSine,     450,   50,  60, kExp,   0,  450, 850,  kNoiseBp,  810,   0, 30, kExp,   0,  25, 350,  kFall, kFall, 200, 250,   0, 0,  90, 90}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::Drum, "DRUM",
    kParamDefs, kParams,
    kPages, (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch), sizeof(Voice), 0,
    kOneObject | kMono | kDecaysHeld | kBends,
    {{"PITCH", kSmooth | kPerHit | kPerBar, {A_TUNE, B_TUNE}, ListenLaw::Add, 120},
     {"DECAY", kPerHit | kPerBar, {A_DECAY, B_DECAY}, ListenLaw::Octaves, 1},
     {"BALANCE", kSmooth | kPerHit | kPerBar, {A_LEVEL, B_LEVEL}, ListenLaw::Balance, 0},
     {"BEND", kSmooth | kPerHit | kPerBar, {A_BEND, B_BEND}, ListenLaw::Scale, 0}},
    init, compile, start, release, render, cost, shed, tail, level, presetRows(kPresets), needs,
};

}  // namespace drum
}  // namespace engines
