// Written natively from public techniques: asynchronous granular synthesis (Roads), a window whose halves add to one,
// 4-point Hermite interpolation. Mutable Instruments' Clouds was the reference for behaviour, not for code.
//
// The sample sits in SDRAM and up to eight places in it are read at once, so each grain's span for a control block is
// first copied, in order, to a float buffer on the stack (internal RAM; docs/HARDWARE_AUDIT.md contract rule 8). The
// copy also turns a reversed grain round, puts silence past the sample's ends and low-passes a grain pitched up, or it
// would fold back as false tones.
#include "engines/Grain.h"

#include <math.h>
#include <string.h>

#include "app/SampleLib.h"
#include "engines/EngineDsp.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace grain {
namespace {

using lean::kCtl;   // windows, the envelope and new grains move every kCtl samples
// a full-scale sample at velocity 127: -6 dBFS, room for a dense cloud that adds in phase
constexpr float kLevel = 0.5f / 32768.0f;
constexpr float kNearlyShut = 0.9999f;
constexpr float kIdle = dsp::kTailEnd;
constexpr float kLog2Of1e3 = -9.96578428f;
constexpr int kFracBits = 24;   // a place in a run: 8.24 fixed point, exact however the host cuts the block
constexpr uint32_t kFracMask = (1u << kFracBits) - 1u;
constexpr float kFracUnit = 1.0f / (float)(1u << kFracBits);
// frames per output sample (two octaves up); a higher note drops by octaves, in tune
constexpr int kMaxStep = 4;
constexpr int kTaps = 4;   // one behind, two ahead
constexpr int kFetch = 4;   // frames at a time
constexpr int kSpan = kCtl * kMaxStep + kTaps + 1;
// frames a sample from which a grain is low-passed: under it little folds, over 16 kHz only
constexpr float kBent = 1.2f;
constexpr float kBentTo = 2.4f;   // up to which: past it a half-band hardly helps and costs twice as much
constexpr int kReach = 3;   // the low-pass's, to each side, frames
constexpr float kMinSizeMs = 5.0f, kMaxSizeMs = 1000.0f;
constexpr float kMinOverlap = 0.25f;   // at DENSITY 0
constexpr float kShedOverlap = 3.0f;
// SPRAY loosens the timing too, all of it from 250 on (even spacing buzzes at its rate)
constexpr float kLoose = 4.0f;
constexpr float kPan = 0.7f;   // at WIDTH 1000 (linear, so the sides add to the centre's)

inline bool bent(float step) { return step > kBent && step <= kBentTo; }

enum Stage : uint8_t { kIdleStage, kAttack, kDecay, kRelease };

struct Patch {
    const app::SampleItem* item;   // its audio is taken at the note's start: it may load after this was compiled
    float position, spray, scan, sizeN, density, jitter;   // sizeN: samples; density: log2 of the overlap
    float reverse, shimmer, tune, detune, width;   // tune, detune: octaves
    float attackN, decayK, releaseK, sus;   // the K: per control block
    float usualStep, bentStep;   // at note 60, for cost(): the mean, and the low-passed grains' part
    float gain;   // with the full scale of 16 bits
    float maxOverlap, minN, maxN, invSr, tail;
    uint8_t linear;   // 2-point reads
};

struct Grain {
    const int16_t* data;   // a re-strike may play another sample while this one rings
    int32_t len, pos;   // frames; pos: at ph 0
    uint32_t ph, step;   // 8.24 frames past pos, and per sample
    float g, dg, amp;   // the gain now, its slope, the grain's level
    float win, winInc;   // 0..1 at the end of this control block
    float pan;   // the side's share of the middle
    int8_t dir;   // 1, or -1: backwards
    // old: the note before's (its envelope is in amp); onset: a note's first grain, no fade-in
    uint8_t on, old, onset;
};

struct Voice {   // all-zero is idle
    Grain grain[kGrains];
    const int16_t* data;
    int32_t len;
    float ratio;   // the sample's rate over ours
    float pitch;   // the note, octaves from the sample's own
    float vel, env, next, scan;   // samples to the next grain; frames the reading place has moved
    float attackLeft;
    uint32_t rng;
    int32_t ctl;   // samples of this control block not handed out yet
    // the control block rendered whole: a note begins anywhere, and cutting would restart every grain's run
    float mid[kCtl], side[kCtl];
    dsp::Level lv;
    uint8_t active, stage, oneShot, first;   // first: the first grain is still to come
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "Grain patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "Grain voice over the cap");

// The longest a grain rings on once a new note has the voice.
constexpr float kLetGoMs = 40.0f;

inline float unit(int16_t v) { return (float)v * 0.001f; }
inline float rnd01(uint32_t& s) { return (float)(dsp::xorshift(s) >> 8) * (1.0f / 16777216.0f); }   // [0, 1)

// At an overlap of two, a falling half and the next rising one add to exactly one.
inline float window(float p) {
    const float u = p < 0.5f ? 2.0f * p : 2.0f - 2.0f * p;
    return u <= 0.0f ? 0.0f : u * u * (3.0f - 2.0f * u);
}

float perBlock(int16_t ms, float sr) {
    return lean::fastExp2(kLog2Of1e3 * (float)kCtl / ((float)(ms > 1 ? ms : 1) * 0.001f * sr));
}

__attribute__((noinline, optimize("Os"))) void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    const float sr = ctx.sampleRate;
    const app::SampleLib* lib = ctx.samples;
    const int s = v[SAMPLE];
    int shift = 0;
    if (lib && s >= 0 && s < lib->count) {
        P.item = &lib->items[s];
        shift = lib->keyShift(s, 0);   // a pitched sample's root to C, which note 60 is
    }
    P.position = unit(v[POSITION]);
    P.spray = 0.5f * unit(v[SPRAY]);
    P.scan = unit(v[SCAN]);
    P.sizeN = (float)v[SIZE] * 0.001f * sr;
    P.minN = kMinSizeMs * 0.001f * sr;
    P.maxN = kMaxSizeMs * 0.001f * sr;
    P.density = lean::fastLog2(kMinOverlap) + unit(v[DENSITY]) * lean::fastLog2((float)kOverlap / kMinOverlap);
    P.maxOverlap = (float)kOverlap;
    P.jitter = lean::fclamp(kLoose * unit(v[SPRAY]), 0.0f, 1.0f);
    P.reverse = unit(v[REVERSE]);
    P.shimmer = unit(v[SHIMMER]);
    P.tune = ((float)v[TUNE] * 0.1f + (float)shift) * (1.0f / 12.0f);
    P.detune = unit(v[DETUNE]) * (1.0f / 12.0f);
    P.width = kPan * unit(v[WIDTH]);
    P.attackN = (float)v[ATTACK] * 0.001f * sr;
    P.decayK = perBlock(v[DECAY], sr);
    P.releaseK = perBlock(v[RELEASE], sr);
    P.sus = unit(v[SUSTAIN]);
    P.invSr = 1.0f / sr;
    const float plain = lean::fastExp2(P.tune), step = plain * (1.0f + P.shimmer);
    P.usualStep = step < (float)kMaxStep ? step : (float)kMaxStep;
    P.bentStep =
        (bent(plain) ? plain * (1.0f - P.shimmer) : 0.0f) + (bent(2.0f * plain) ? 2.0f * plain * P.shimmer : 0.0f);
    P.gain = kLevel * lean::fastExp2((float)v[GAIN] * (0.1f / 6.0206f));
    P.tail = (float)(v[ATTACK] + v[DECAY]) * 0.001f;
}

// Takes back the last n samples of a run, rendered but not heard.
void back(Grain& g, int n) {
    const int32_t at = (int32_t)(g.ph - (uint32_t)n * g.step);
    g.pos += g.dir * (at >> kFracBits);
    g.ph = (uint32_t)at & kFracMask;
    g.g -= (float)n * g.dg;
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx& ctx) {
    Voice& v = *static_cast<Voice*>(voice);
    const Patch& P = *static_cast<const Patch*>(patch);
    if (!v.active) memset(&v, 0, sizeof v);
    for (Grain& g : v.grain)
        if (g.on) back(g, v.ctl);
    // the note before leaves through its grains: each keeps its envelope's level and shuts within kLetGoMs, so nothing
    // steps and a roll never piles up
    const float letGo = 500.0f / kLetGoMs * P.invSr;
    for (Grain& g : v.grain) {
        if (!g.on) continue;
        if (!g.old) {
            g.old = 1;
            g.amp *= v.env;
        }
        if (g.win < 0.5f) g.win = g.onset ? 0.5f : 1.0f - g.win;
        if (g.win >= 1.0f) g.win = kNearlyShut;   // it gets a whole control block to close in
        if (g.winInc < letGo) g.winInc = letGo;
    }
    const int16_t* data = P.item ? P.item->data : nullptr;
    v.active = 1;
    v.ctl = 0;   // the control grid starts at the note
    v.stage = kIdleStage;
    v.env = 0.0f;
    v.first = 0;
    if (!data || P.item->length < 2 || !P.item->rate) return;   // not loaded (yet): silent, and what rings goes on
    v.data = data;
    v.len = (int32_t)P.item->length;
    v.ratio = (float)P.item->rate * P.invSr;
    v.pitch = ((float)(ev.note >= 0 ? ev.note - 60 : 0) + (float)ev.detune * 0.01f) * (1.0f / 12.0f);
    v.vel = dsp::velGain(ev.vel);
    v.rng = dsp::laneSeed(ev.lane, ev.note);   // the same cloud every hit; another for each note of a chord
    v.next = 0.0f;
    v.scan = 0.0f;
    v.lv = dsp::Level{};
    v.oneShot = P.sus <= 0.0f || ev.gate == 0;   // gate 0: the engine decides
    v.attackLeft = P.attackN;
    v.stage = kAttack;
    v.first = 1;
}

void release(void* voice) {
    Voice& v = *static_cast<Voice*>(voice);
    if (v.active && !v.oneShot && v.stage != kIdleStage) v.stage = kRelease;
}

void stepEnvelope(Voice& v, const Patch& P) {
    switch (v.stage) {
        case kAttack:
            if (P.attackN <= 0.0f) v.attackLeft = 0.0f;
            // ATTACK turned under the note: on from where it is
            else if (v.env != 1.0f - v.attackLeft / P.attackN) v.attackLeft = P.attackN * (1.0f - v.env);
            v.attackLeft -= (float)kCtl;
            if (v.attackLeft <= 0.0f) {
                v.env = 1.0f;
                v.stage = kDecay;
            } else v.env = 1.0f - v.attackLeft / P.attackN;
            break;
        case kDecay: {
            const float s = v.oneShot ? 0.0f : P.sus;
            v.env = s + (v.env - s) * P.decayK;
            if (v.oneShot && v.env < kIdle) {
                v.env = 0.0f;
                v.stage = kIdleStage;
            }
            break;
        }
        case kRelease:
            v.env *= P.releaseK;
            if (v.env < kIdle) {
                v.env = 0.0f;
                v.stage = kIdleStage;
            }
            break;
        default: break;
    }
}

// With `hurry` (a note's first grain) and no slot free, the grain nearest its end closes in this control block and the
// note starts on the next (0.4 ms).
Grain* freeSlot(Voice& v, bool hurry) {
    Grain* last = nullptr;
    for (Grain& g : v.grain) {
        if (!g.on) return &g;
        if (!last || g.win > last->win) last = &g;
    }
    if (hurry) last->win = 1.0f;
    return nullptr;
}

// `wait`: samples into this control block. Listens are read only here: they move the cloud, never a grain.
void spawn(Voice& v, const Patch& P, const ModIn& mod, Grain& g, float wait, float overlap, float size) {
    // always as many draws, in this order: a knob changes what they do, not which grain gets which
    const float uPos = rnd01(v.rng) * 2.0f - 1.0f, uPitch = rnd01(v.rng) * 2.0f - 1.0f,
                uPan = rnd01(v.rng) * 2.0f - 1.0f;
    const bool up = rnd01(v.rng) < P.shimmer, back = rnd01(v.rng) < P.reverse;
    float step =
        v.ratio * lean::fastExp2(v.pitch + P.tune + mod.listen[3] + mod.bend + P.detune * uPitch + (up ? 1.0f : 0.0f));
    while (step > (float)kMaxStep) step *= 0.5f;
    // kept whole inside the sample where that is long enough
    const float len = (float)v.len, span = size * step;
    float at = lean::fclamp(P.position + mod.listen[0], 0.0f, 1.0f) * len + v.scan;
    at -= len * (float)lean::floorInt(at / len);   // SCAN goes round
    at += P.spray * uPos * len;
    const float top = len - span;
    at = lean::fclamp(at, 0.0f, top > 0.0f ? top : 0.0f);
    g.data = v.data;
    g.len = v.len;
    g.dir = back ? -1 : 1;
    // `wait` samples of run-up, the window shut, to a fraction of a frame
    const float lead = wait * step;
    const int32_t whole = (int32_t)lead + 1;
    g.pos = back ? (int32_t)(at + (span < len ? span : len)) - 1 + whole : (int32_t)at - whole;
    g.ph = (uint32_t)(((float)whole - lead) * (float)(1u << kFracBits));
    g.step = (uint32_t)(step * (float)(1u << kFracBits));
    g.winInc = 1.0f / size;
    g.win = -wait * g.winInc;
    g.g = 0.0f;
    g.amp = P.gain * v.vel * (overlap > 1.0f ? 1.0f / sqrtf(overlap) : 1.0f);
    g.pan = v.first ? 0.0f : P.width * uPan;   // the first in the middle: a hit lands where the lane is
    g.onset = v.first;
    g.old = 0;
    g.on = 1;
    v.first = 0;
}

// The start of a control block. False once nothing sounds.
bool control(Voice& v, const Patch& P, const ModIn& mod) {
    const bool ringing = v.stage != kIdleStage;
    for (Grain& g : v.grain)
        if (g.win >= 1.0f) g.on = 0;
    stepEnvelope(v, P);
    if (ringing) {
        if (v.next < (float)kCtl) {
            const float size = lean::fclamp(P.sizeN * lean::fastExp2(2.0f * mod.listen[1]), P.minN, P.maxN);
            const float overlap =
                lean::fclamp(lean::fastExp2(P.density + 2.0f * mod.listen[2]), kMinOverlap, P.maxOverlap);
            Grain* g = freeSlot(v, v.first);
            if (g) spawn(v, P, mod, *g, v.next > 0.0f ? v.next : 0.0f, overlap, size);
            if (g || !v.first) {
                v.next += size / overlap * (1.0f + P.jitter * (rnd01(v.rng) * 2.0f - 1.0f));
                if (v.next < 0.0f) v.next = 0.0f;
            }
        }
        if (!v.first) v.next -= (float)kCtl;
        v.scan += P.scan * v.ratio * (float)kCtl;
        const float len = (float)v.len;
        if (v.scan >= len || v.scan <= -len) v.scan -= len * (float)lean::floorInt(v.scan / len);
    }
    bool any = v.stage != kIdleStage;
    for (Grain& g : v.grain) {
        if (!g.on) continue;
        any = true;
        g.win += (float)kCtl * g.winInc;
        if (!g.old && v.stage == kIdleStage) g.win = 1.0f;   // the envelope has ended: its grains need not play out
        const float w = g.win >= 1.0f ? 0.0f : g.onset && g.win < 0.5f ? 1.0f : window(g.win);
        const float to = g.amp * w * (g.old ? 1.0f : v.env);
        g.dg = (to - g.g) * (1.0f / (float)kCtl);
    }
    return any;
}

// A run's frames in reading order; silence past the sample's ends. Reads on to a whole number of fetches.
inline void stage(const Grain& g, float* s, int n, int before) {
    int32_t at = g.pos - g.dir * before;
    n = (n + kFetch - 1) & ~(kFetch - 1);
    if (at >= 0 && at < g.len && at + g.dir * (n - 1) >= 0 && at + g.dir * (n - 1) < g.len) {
        const int16_t* d = g.data + at;
        if (g.dir > 0) {
            for (const float* const end = s + n; s < end; s += kFetch, d += kFetch) {
                const int a = d[0], b = d[1], c = d[2], e = d[3];
                s[0] = (float)a;
                s[1] = (float)b;
                s[2] = (float)c;
                s[3] = (float)e;
            }
        } else
            for (int k = 0; k < n; ++k) s[k] = (float)d[-k];
        return;
    }
    for (int k = 0; k < n; ++k, at += g.dir) s[k] = at >= 0 && at < g.len ? (float)g.data[at] : 0.0f;
}

// A half-band low-pass (its other taps are 0) over n frames, in place: s[k] becomes the frame that stood kReach on.
// `amount` 0..1. Four at a time, each frame read once: this is most of a pitched-up grain's cost.
inline void halfBand(float* s, int n, float amount) {
    const float mid = 1.0f - 0.5f * amount, side = (9.0f / 32.0f) * amount, edge = (-1.0f / 32.0f) * amount;
    const auto at = [&](float a, float c, float d, float e, float g) {
        return mid * d + side * (c + e) + edge * (a + g);
    };
    float a = s[0], b = s[1], c = s[2], d = s[3], e = s[4], f = s[5];
    int k = 0;
    for (; k + 4 <= n; k += 4) {
        const float g = s[k + 6], h = s[k + 7], i = s[k + 8], j = s[k + 9];
        s[k] = at(a, c, d, e, g);
        s[k + 1] = at(b, d, e, f, h);
        s[k + 2] = at(c, e, f, g, i);
        s[k + 3] = at(d, f, g, h, j);
        a = e;
        b = f;
        c = g;
        d = h;
        e = i;
        f = j;
    }
    for (; k < n; ++k) {
        const float g = s[k + 6];
        s[k] = at(a, c, d, e, g);
        a = b;
        b = c;
        c = d;
        d = e;
        e = f;
        f = g;
    }
}

// A control block from the frames at s, added to mid and side. Returns the last gain.
__attribute__((noinline)) float read(const float* __restrict s, uint32_t ph, uint32_t step, float a, float dg,
                                     float pan, float* __restrict mid, float* __restrict side) {
    // The cubic as a line and what bends it: most steps don't wait for each other. Horner's chain has as many and
    // stalls the M7 four cycles in ten.
    for (int j = 0; j < kCtl; ++j) {
        const float* x = s + (ph >> kFracBits);
        const float x0 = x[0], x1 = x[1], x2 = x[2], x3 = x[3];
        const float c = x2 - x0, d = x1 - x2, h = x3 - x0;
        const float f = (float)(int32_t)(ph & kFracMask) * kFracUnit;
        const float e = h + 3.0f * d, w = c + 2.0f * d;
        const float hf = 0.5f * f;
        const float bend = e * f - w, much = hf * f - hf;
        ph += step;
        a += dg;
        const float y = ((x1 - d * f) + much * bend) * a;
        mid[j] += y;
        side[j] += y * pan;
    }
    return a;
}

__attribute__((noinline)) float readLinear(const float* __restrict s, uint32_t ph, uint32_t step, float a, float dg,
                                           float pan, float* __restrict mid, float* __restrict side) {
    for (int j = 0; j < kCtl; ++j) {
        const float* x = s + (ph >> kFracBits);
        const float y = (x[1] + (float)(int32_t)(ph & kFracMask) * kFracUnit * (x[2] - x[1])) * (a += dg);
        ph += step;
        mid[j] += y;
        side[j] += y * pan;
    }
    return a;
}

void play(Grain& g, bool linear, float* mid, float* side) {
    float s[kSpan + 2 * kReach + kFetch - 1];
    const uint32_t end = g.ph + (uint32_t)kCtl * g.step;
    const int n = (int)((end - g.step) >> kFracBits) + kTaps;
    const float up = (float)g.step * kFracUnit;
    const bool half = !linear && bent(up);
    stage(g, s, half ? n + 2 * kReach : n, half ? 1 + kReach : 1);   // (the interpolator's one point behind)
    if (half) halfBand(s, n, fminf(2.0f * (up - 1.0f), 1.0f));   // all of it from 1.5 frames a sample
    // two calls: the packed code's check can't follow a pointer
    if (linear) g.g = readLinear(s, g.ph, g.step, g.g, g.dg, g.pan, mid, side);
    else g.g = read(s, g.ph, g.step, g.g, g.dg, g.pan, mid, side);
    g.pos += g.dir * (int32_t)(end >> kFracBits);
    g.ph = end & kFracMask;
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        for (int i = 0; i < n;) {
            if (v.ctl == 0) {
                if (!control(v, P, mod)) {
                    v.active = 0;
                    break;
                }
                v.ctl = kCtl;
                memset(v.mid, 0, sizeof v.mid);
                memset(v.side, 0, sizeof v.side);
                for (Grain& g : v.grain)
                    if (g.on) play(g, P.linear, v.mid, v.side);
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            const float *mid = v.mid + (kCtl - v.ctl), *side = v.side + (kCtl - v.ctl);
            float pk = 0.0f;
            for (int j = 0; j < m; ++j) {   // a side is middle +- rest, so the louder is the two sizes together
                const float c = mid[j], d = r ? side[j] : 0.0f;   // a mono caller gets the middle
                pk = fmaxf(pk, fabsf(c) + fabsf(d));
                l[i + j] += c + d;
                if (r) r[i + j] += c - d;
            }
            v.lv.add(pk, m);
            v.ctl -= m;
            i += m;
        }
        if (!v.active) memset(&v, 0, sizeof v);
        else alive |= 1u << vi;
    }
    return alive;
}

float level(const void* voice) {
    const Voice& v = *static_cast<const Voice*>(voice);
    return v.active ? v.lv.rising(v.stage == kAttack, v.vel) : 0.0f;
}

// Voice units (1 u = one plain lean voice, 5,330 M7 instructions a block), fitted under QEMU (engine.grain,
// engine.grain.shed) for a held note at note 60: reads, copying out of SDRAM, low-passing. Short or low notes cost less
// (1.2 u struck 16 times a second, where this says 2.0); a worst block about 1.4 times it.
__attribute__((optimize("Os"))) float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const float want = lean::fastExp2(P.density), n = want < P.maxOverlap ? want : P.maxOverlap;
    return 0.13f + n * ((P.linear ? 0.2f : 0.27f + 0.06f * P.bentStep) + 0.045f * P.usualStep);
}

// Rung 0: 2-point reads and no low-pass. Rung 1: at most kShedOverlap grains. Every note still sounds.
void shed(void* patch, uint16_t mask) {
    Patch& P = *static_cast<Patch*>(patch);
    if (mask & 1u) P.linear = 1;
    if (mask & 2u) P.maxOverlap = kShedOverlap;
}

float tail(const void* patch) { return static_cast<const Patch*>(patch)->tail; }

void init(void*, const HitCtx&) {}   // no arena: the sample is the library's

using core::Display;
constexpr uint8_t kLv = core::kLive;   // a performance knob
constexpr ParamDef kParamDefs[kParams] = {
    {"SAMPLE", 0, app::kMaxSamples - 1, 0, Display::Sample, 0, nullptr},
    {"POSITION", 0, 1000, 100, Display::Permille, kLv, nullptr},
    {"SPRAY", 0, 1000, 100, Display::Permille, kLv, nullptr},
    {"SCAN", -2000, 2000, 0, Display::Bipolar, kLv, nullptr},
    {"SIZE", (int16_t)kMinSizeMs, (int16_t)kMaxSizeMs, 120, Display::Ms, kLv, nullptr},
    {"DENSITY", 0, 1000, 700, Display::Permille, kLv, nullptr},
    {"REVERSE", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"GAIN", 0, 240, 0, Display::TenthDb, kLv, nullptr},
    {"TUNE", -240, 240, 0, Display::Semis, kLv, nullptr},
    {"DETUNE", 0, 1000, 100, Display::Permille, kLv, nullptr},
    {"SHIMMER", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"WIDTH", 0, 1000, 500, Display::Permille, kLv, nullptr},
    {"ATTACK", 0, 8000, 0, Display::Ms, kLv, nullptr},
    {"DECAY", 5, 16000, 1500, Display::Ms, kLv, nullptr},
    {"SUSTAIN", 0, 1000, 0, Display::Permille, kLv | kLowFine, nullptr},
    {"RELEASE", 5, 16000, 400, Display::Ms, 0, nullptr},
};
constexpr PageDef kPages[] = {
    {"CLOUD", Group::Excite, {SAMPLE, POSITION, SPRAY, SCAN, SIZE, DENSITY, REVERSE, GAIN}},
    {"BODY", Group::Body, {TUNE, DETUNE, SHIMMER, WIDTH, ATTACK, DECAY, SUSTAIN, RELEASE}},
};

}   // namespace

// The presets the kernel bounds pin (tests/engines/test_grain.cpp), on built-in samples (app/SampleLib.cpp: 7 Crash, 8
// Conga, 10 Bass Stab, 6 Hat Open), so they need no card.
//               SMP  POS SPRAY SCAN SIZE DENS  REV GAIN | TUNE DET SHIM WIDTH ATK  DEC  SUS  REL
const Preset kPresets[] = {
    {"FROST", {7, 150, 200, 0, 180, 900, 300, 60, 0, 150, 250, 800, 60, 2400, 0, 800}},
    {"HAZE", {10, 120, 60, 0, 140, 950, 200, 90, 120, 120, 200, 700, 40, 1800, 0, 600}},
    {"STUTTER", {8, 0, 0, 100, 30, 700, 0, 0, 0, 0, 0, 300, 0, 300, 0, 100}},
    {"GRAVEL", {6, 50, 300, 0, 16, 500, 400, 0, -120, 600, 0, 900, 0, 700, 0, 150}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::Grain,
    "GRAIN",
    kParamDefs,
    kParams,
    kPages,
    (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch),
    sizeof(Voice),
    0,
    kChords | kNeedsSamples | kBends,
    {{"POSITION", kSmooth | kPerHit | kPerBar, {POSITION, kNoParam}, ListenLaw::Add, 1000},
     {"SIZE", kSmooth | kPerHit | kPerBar, {SIZE, kNoParam}, ListenLaw::Octaves, 2},
     {"DENSITY", kSmooth | kPerHit | kPerBar, {DENSITY, kNoParam}, ListenLaw::Add, 436},
     {"TUNE", kSmooth | kPerHit | kPerBar, {TUNE, kNoParam}, ListenLaw::Add, 120}},
    init,
    compile,
    start,
    release,
    render,
    cost,
    shed,
    tail,
    level,
    presetRows(kPresets),
};

}   // namespace grain
}   // namespace engines
