#include "gfx/PrismFace.h"

#include <math.h>
#include <string.h>

#include "app/Fmt.h"
#include "audio/WaveBanks.h"
#include "engines/Prism.h"
#include "gfx/ArtPixel.h"
#include "gfx/WaveScratch.h"
#include "gfx/fonts/Fonts.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {

Waves gWaves;
Columns gColumns;
PictureVoice gPictureVoice;
uint32_t waveKey(uint32_t salt, const int16_t* v, int n, uint32_t more) {
    uint32_t h = 2166136261u ^ salt;
    auto add = [&](uint32_t x) { h = (h ^ x) * 16777619u; };
    for (int i = 0; i < n; ++i) add((uint16_t)v[i]);
    add(more);
    return h ? h : 1;
}

namespace {

namespace F = fonts;
namespace px = engines::prism;
using art::kPx;

constexpr uint32_t kInk = 0xf0e8d8, kDim = 0x9a8d7c, kRule = 0x241e19, kOff = 0x4f463c, kHot = 0xfff6e6;
constexpr uint32_t kTwo = 0x5cb8b0, kSubC = 0x9a87c8;   // OSC 2 and the sub, wherever a PRISM page shows them
constexpr int kTop = 87, kH = 366, kBase = kTop + kH - 48;   // the picture's floor, over the footer line
constexpr int kFootY = kTop + kH - 35;                       // that line, clear of the side capsules
constexpr int kMid = kTop + 176, kAmp = 114;                // a wave's centre line and full swing
constexpr int kCols = kWaveCols;
constexpr float kRate = 48000.0f;

float u01(int v) { return (float)v * 0.001f; }
int iround(float x) { return (int)floorf(x + 0.5f); }
float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
float cutHz(float oct) { return 20.0f * powf(2.0f, clampf(oct, 0.0f, 9.965784f)); }   // octaves over 20 Hz, held at 20 kHz

void line(Canvas& cv, int x, const char* s, uint32_t c, Align a = Align::Left) {   // the footer line
    cv.text(F::kDisplay600_16, x, kFootY, s, c, a);
}

// ---- the sound's wave, played by the engine itself: one voice, held, its filter open. Two cycles of the note fill the width.
constexpr int kLead = 960;          // samples played first: the DC blocker settles

enum Layer { kFull, kOsc, kTwoAlone, kSubAlone, kClean };

void play(const int16_t* v, Layer what, const audio::WaveBanks* banks, float gain, Wave& out) {
    int16_t e[px::kParams];
    memcpy(e, v, sizeof e);
    static constexpr struct { uint8_t param; int16_t value; } kBare[] = {   // the rest of the patch out of the way
        {px::CUTOFF, 1000}, {px::RESO, 0}, {px::FTYPE, px::kLp}, {px::FENV, 0}, {px::KEYTRK, 0}, {px::DRIVE, 0}, {px::VEL_CUT, 0},
        {px::F2_TYPE, 0}, {px::LOW_CUT, 0}, {px::HI_CUT, 0}, {px::ENV_TIMB, 0}, {px::VEL_TIMB, 0}, {px::LFO_DEPTH, 0},
        {px::ATTACK, 0}, {px::SUSTAIN, 1000}, {px::GAIN, 0}, {px::TUNE, 600}, {px::FINE, 0}};
    for (const auto& k : kBare) e[k.param] = k.value;
    if (what != kFull) { e[px::GRIT_MIX] = 0; e[px::CLIP] = 0; }
    if (what == kOsc || what == kTwoAlone) { e[px::O2_LEVEL] = 0; e[px::SUB] = 0; e[px::NOISE] = 0; e[px::OSC_LEVEL] = 0; }
    if (what == kTwoAlone) {   // OSC 2 is VA's wave, or a card bank's frame
        const bool bank = v[px::MODEL] != px::kVa && v[px::O2_BANK] >= 0;
        e[px::MODEL] = bank ? px::kWavetable : px::kVa;
        e[px::BANK] = v[px::O2_BANK];
        e[px::SHAPE] = v[px::O2_SHAPE] > 0 ? v[px::O2_SHAPE] : 0;
        e[px::TIMBRE] = bank ? e[px::SHAPE] : 0;
        e[px::MORPH] = 0;
        e[px::TUNE] = (int16_t)(600 + v[px::O2_TUNE]);
        e[px::FINE] = v[px::O2_FINE];
    }
    if (what == kSubAlone) { e[px::O2_LEVEL] = 0; e[px::NOISE] = 0; e[px::OSC_LEVEL] = -600; e[px::SUB] = 1000; }

    uint8_t *const patch = gPictureVoice.patch, *const voice = gPictureVoice.voice;
    memset(voice, 0, sizeof gPictureVoice.voice);
    const engines::HitCtx ctx{kRate, nullptr, nullptr, nullptr, banks};
    px::kDesc.compile(e, ctx, patch);
    core::NoteEvent ev{};
    ev.gate = 0xFFFF; ev.note = 62; ev.detune = 37; ev.vel = 127;   // 300 Hz: 160 samples a cycle, so a column a sample
    px::kDesc.start(voice, patch, ev, ctx);
    void* const voices[1] = {voice};
    engines::ModIn mod{};
    static float buf[kCols + 16];
    constexpr int kSeg = 16;   // the most render() takes
    float peak = 1e-4f;
    for (int at = -kLead; at < kCols; at += kSeg) {
        float seg[kSeg] = {};
        px::kDesc.render(voices, 1, patch, mod, seg, nullptr, kSeg);
        mod.t += kSeg;
        for (int i = 0; i < kSeg && at >= 0; ++i) {
            buf[at + i] = seg[i];
            if (at + i < kCols && fabsf(seg[i]) > peak) peak = fabsf(seg[i]);
        }
    }
    const float k = (peak > 1e-3f ? 127.0f / peak : 0.0f) * gain;
    const float sine = what == kTwoAlone && v[px::O2_SHAPE] < 0 && !(v[px::MODEL] != px::kVa && v[px::O2_BANK] >= 0) ? -u01(v[px::O2_SHAPE]) : 0.0f;
    for (int i = 0; i < kCols; ++i) {
        float y = clampf(buf[i] * k, -127.0f, 127.0f);
        if (sine > 0.0f) y += sine * (127.0f * gain * sinf(1.5707963f * y / (127.0f * gain)) - y);   // O2 SHAPE under 0: the triangle, rounded into the sine
        out.y[i] = (int8_t)iround(y);
    }
}

uint32_t keyOf(const PrismFaceIn& in, uint32_t page) { return waveKey(page, in.v, px::kParams, in.banks ? in.banks->gen() + 1 : 0); }

// How hard the last note still sounds, 0..1: its attack, then its decay toward SUSTAIN (60 dB over DECAY), and nothing once it is over.
float level(const PrismFaceIn& in) {
    if (!in.sounding) return 0.0f;
    const int16_t* v = in.v;
    const float t = (float)in.ageMs, a = (float)v[px::ATTACK];
    if (t < a) return t / a;
    const float s = u01(v[px::SUSTAIN]);
    return s + (1.0f - s) * expf(-6.9078f * (t - a) / (float)(v[px::DECAY] > 0 ? v[px::DECAY] : 1));
}

void trace(Canvas& cv, const Wave& w, float amp, uint32_t c, int thickness) {
    int16_t* const ys = gColumns.a;
    for (int i = 0; i < kCols; ++i) {
        const int y = kMid - art::snap(iround((float)w.y[i] * amp * (float)kAmp / 127.0f));
        for (int j = 0; j < kPx; ++j) ys[i * kPx + j] = (int16_t)y;
    }
    cv.curve(0, ys, kWidth, thickness, c);
}

// The wave swells with each note while the lane plays (in steps, so a held level redraws nothing) and stands at full size when it stops.
constexpr int kSwell = 4;
int swellOf(const PrismFaceIn& in) { return in.playing ? iround(level(in) * (float)kSwell) : kSwell; }
void struck(Canvas& cv, const Wave& w, const PrismFaceIn& in, float amp = 1.0f) {
    const int s = swellOf(in);
    trace(cv, w, amp * (0.4f + 0.6f * (float)s / (float)kSwell), in.playing && s == kSwell ? kHot : in.acc, 4);
}

void legend(Canvas& cv, int& x, const char* name, uint32_t c) {
    cv.fill(x, kFootY + 4, 4 * kPx, 4 * kPx, c);
    x += 5 * kPx + 3;
    x += cv.text(F::kDisplay600_16, x, kFootY, name, kDim) + 24;
}

// ---- OSC as a scene: the sound's wave is the hem of the northern lights over a frozen bay (tools/art/north_ice.py). OSC 2 is a second curtain
// behind it, the sub the third, NOISE the snow. A hit sends a light along the hem, as long and as bright as the note is loud.
constexpr int kSkyMid = 222, kSkyAmp = 84;
constexpr uint32_t kNight = 0x101a30;
int hemOf(const Wave& w, int col, float amp) { return kSkyMid - iround((float)w.y[col] * amp * (float)kSkyAmp / 127.0f); }
void curtain(Canvas& cv, const Wave& w, float amp, uint32_t c, int folds) {
    int16_t* const ys = gColumns.a;
    for (int k = folds; k >= 0; --k) {   // the folds above the hem, each fainter
        const int up = k * 12;
        for (int i = 0; i < kCols; ++i)
            for (int j = 0; j < kPx; ++j) ys[i * kPx + j] = (int16_t)(hemOf(w, i, amp) - up);
        cv.curve(0, ys, kWidth, k ? 9 : 4, k ? mix(c, kNight, 110 - 28 * k) : c);
    }
}
void lightsFace(Canvas& cv, const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float o2 = fabsf(u01(v[px::O2_LEVEL])), sub = u01(v[px::SUB]);
    const uint32_t key = keyOf(in, 1);
    if (gWaves.key != key) {
        gWaves.key = key;
        play(v, kFull, in.banks, 1.0f, gWaves.a);
        if (o2 > 0.0f) play(v, kTwoAlone, in.banks, o2, gWaves.b);
        if (sub > 0.0f) play(v, kSubAlone, in.banks, sub, gWaves.c);
    }
    if (sub > 0.0f) curtain(cv, gWaves.c, 1.0f, mix(kSubC, kNight, 130), 0);
    if (o2 > 0.0f) curtain(cv, gWaves.b, 1.0f, mix(kTwo, kNight, 130), 0);
    curtain(cv, gWaves.a, 1.0f, in.acc, 3);
    if (in.playing) {   // the light on the hem: once across in half a second, then again while the note holds
        const float loud = level(in);
        constexpr uint32_t kSweepMs = 600;
        const int half = iround(loud * 24.0f), at = (int)(in.ageMs % kSweepMs * (uint32_t)(kCols + 48) / kSweepMs) - 24;
        const int from = at - half < 0 ? 0 : at - half, to = at + half > kCols ? kCols : at + half;
        if (to > from && half > 0) {
            int16_t* const ys = gColumns.a;
            for (int i = from; i < to; ++i)
                for (int j = 0; j < kPx; ++j) ys[(i - from) * kPx + j] = (int16_t)hemOf(gWaves.a, i, 1.0f);
            cv.curve(from * kPx, ys, (to - from) * kPx, 7, mix(kHot, in.acc, 80 + iround(175.0f * loud)));
        }
    }
    constexpr int kFlakes = 12;
    for (int i = 0; i < kFlakes; ++i) {
        const int size = (v[px::NOISE] / 8 + i) / kFlakes;   // each click grows one of them
        if (size > 0) cv.fill(40 + i * 76 - size / 2, 130 + i * 113 % 260 - size / 2, size + 1, size + 1, 0xe4ecf4);
    }
    int x = 24;   // their names along the foot, as on OSC 2's page: on the curtains the waves ran through them
    if (o2 > 0.0f) legend(cv, x, "OSC 2", kTwo);
    if (sub > 0.0f) legend(cv, x, "SUB", kSubC);
}

// OSC 2 over osc 1. RING folds osc 1 into its product with OSC 2; OSC1 LEVEL is the height of both, in dB, beside a sub that keeps its own.
void osc2Face(Canvas& cv, const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float o2 = fabsf(u01(v[px::O2_LEVEL])), sub = u01(v[px::SUB]);
    const uint32_t key = keyOf(in, 2);
    if (gWaves.key != key) {
        gWaves.key = key;
        play(v, kOsc, in.banks, 1.0f, gWaves.a);
        play(v, kTwoAlone, in.banks, 1.0f, gWaves.b);
        if (sub > 0.0f) play(v, kSubAlone, in.banks, sub, gWaves.c);
        if (v[px::RING] > 0 && !px::needs(v, px::RING))
            for (int i = 0; i < kCols; ++i) gWaves.a.y[i] = (int8_t)iround((float)gWaves.a.y[i] * (1.0f + u01(v[px::RING]) * ((float)gWaves.b.y[i] / 127.0f - 1.0f)));
    }
    const float tall = 1.0f + (float)v[px::OSC_LEVEL] / 600.0f;   // -60 dB: off
    cv.fill(0, kMid, kWidth, 1, kRule);
    int x = 24;
    if (sub > 0.0f) trace(cv, gWaves.c, 1.0f, mix(kSubC, 0x14110e, 130), 3);
    trace(cv, gWaves.a, tall * (0.4f + 0.6f * (float)swellOf(in) / (float)kSwell), kOff, 3);
    if (o2 > 0.0f) struck(cv, gWaves.b, PrismFaceIn{v, in.banks, in.playing, in.sounding, in.ageMs, in.turning, kTwo}, tall);
    else trace(cv, gWaves.b, tall, mix(kTwo, 0x14110e, 90), 3);
    legend(cv, x, o2 > 0.0f ? "OSC 2" : "OSC 2 (LEVEL 0)", kTwo);
    legend(cv, x, "OSC 1", kOff);
    if (sub > 0.0f) legend(cv, x, "SUB", kSubC);
}

// ---- VOICE: the keyboard C1..C8 with the pitches one played middle C sounds, each a string standing on its key with a bead at its top. GAIN is
// the size of the beads; SUB INV stands the sub's string on its head.
constexpr int kKeysLo = 24, kKeysOct = 7;
constexpr int kKeyW = 18, kKeysX = (kWidth - (7 * kKeysOct + 1) * kKeyW) / 2;
constexpr uint8_t kHalf[13] = {1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 15};   // a key's middle from C's edge, in half white keys
bool blackKey(int pc) { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
int keyX(float note) {   // where a pitch stands: a key's middle, and between keys by its cents
    const float n = note - (float)kKeysLo;
    const int o = (int)floorf(n / 12.0f), k = (int)floorf(n) - 12 * o;
    const float f = n - floorf(n);
    return kKeysX + 7 * o * kKeyW + iround(((float)kHalf[k] + f * (float)(kHalf[k + 1] - kHalf[k])) * (float)kKeyW * 0.5f);
}
void string(Canvas& cv, float note, int h, uint32_t c, bool ringing, int i, int bead, bool onHead = false) {
    const int x = keyX(note), y = kBase - 57 - h;
    if (x < 6 || x > kWidth - 6) return;
    cv.fill(x - 1, y, kPx, h, c);
    art::disc(cv, x + 1, onHead ? y + h - bead : y, bead, c);
    if (ringing) {   // the string's belly: a pixel either side, over the middle
        const int side = (i & 1) ? -1 : 1;
        cv.fill(x - 1 + side * 2 * kPx, y + h / 4, kPx, h / 2, mix(c, 0x14110e, 150));
    }
}
void voiceFace(Canvas& cv, const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float note = (float)v[px::TUNE] * 0.1f + (float)v[px::FINE] * 0.01f;
    const bool ringing = in.playing && swellOf(in) > kSwell / 2;
    const int lit = iround(note) - kKeysLo, bead = 6 + v[px::GAIN] / 12;
    for (int black = 0; black < 2; ++black)   // count-ok: two colours of key, the black over the white
        for (int k = 0; k <= 12 * kKeysOct; ++k) {
            if (blackKey(k % 12) != (black == 1)) continue;
            const int w = black ? 12 : kKeyW - 1;
            cv.fill(keyX((float)(kKeysLo + k)) - w / 2, kBase - 51, w, black ? 30 : 51, k == lit ? in.acc : black ? 0x241e19 : 0xcdbd9c);
        }
    if (v[px::SUB] > 0) string(cv, note - 12.0f * (float)(1 + v[px::SUB_OCT]) + (float)v[px::SUB_TUNE] * 0.1f, 90, kSubC, ringing, 1, bead, v[px::SUB_INV] > 0);
    if (v[px::O2_LEVEL]) string(cv, note + (float)v[px::O2_TUNE] * 0.1f + (float)v[px::O2_FINE] * 0.01f, 150, kTwo, ringing, 0, bead);
    const bool saws = v[px::MODEL] == px::kSupersaw, stack = (saws || v[px::MODEL] == px::kWavetable) && v[px::STACK] >= 2;
    if (stack) {   // the members, their detune drawn 12 times wide; SUPERSAW's macros set what WAVETABLE has knobs for
        const int n = v[px::STACK], det = v[saws ? px::SHAPE : px::STACK_DET], side = v[saws ? px::MORPH : px::STACK_MIX];
        for (int i = 0; i < n; ++i) {
            const float off = u01(det) * ((float)i / (float)(n - 1) - 0.5f);
            const bool centre = (n & 1) ? i == n / 2 : (i == n / 2 - 1 || i == n / 2);
            string(cv, note + 12.0f * off, centre ? 210 : 60 + iround(150.0f * u01(side)), in.acc, ringing, i, bead);
        }
    } else {
        string(cv, note, 210, in.acc, ringing, 0, bead);
    }
    app::Text t;
    int x = 24;
    legend(cv, x, stack ? "STACK" : "OSC 1", in.acc);
    if (v[px::O2_LEVEL]) legend(cv, x, "OSC 2", kTwo);
    if (v[px::SUB] > 0) legend(cv, x, "SUB", kSubC);
}

// ---- the filters: magnitude at f for a cutoff fc, from the patch's formulas
struct C { float re, im; };
C mul(C a, C b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
C inv(C a) { const float d = a.re * a.re + a.im * a.im + 1e-12f; return {a.re / d, -a.im / d}; }
C svf(float r, float k, int kind) {   // r = f / fc; 0 low, 1 band (peak 1 / k), 2 high
    const C d = inv({1.0f - r * r, k * r});
    return kind == 0 ? d : kind == 1 ? mul({0.0f, r}, d) : mul({-r * r, 0.0f}, d);
}
C one(const int16_t* v, float f, float fc) {
    const float reso = u01(v[px::RESO]);
    const int type = v[px::FTYPE];
    if (type < px::kLadder) return svf(f / fc, 2.0f - 1.96f * reso, type == px::kLp ? 0 : type == px::kBp ? 1 : 2);
    const bool acid = type == px::kAcid;   // three poles a sixth under the cutoff, or four; the feedback setBlock gives each
    const C p = inv({1.0f, f / (acid ? fc * 0.57735f : fc)});
    C h = mul(mul(p, p), acid ? C{1.0f, 0.0f} : p);
    h = mul(h, p);
    const float k = (acid ? 7.8f : type == px::kClassic ? 3.9f : 3.99f) * reso;
    return mul(h, inv({1.0f + k * h.re, k * h.im}));
}
C two(const int16_t* v, float f, float fc) {   // F2 TYPE 1..4
    const float k = 2.0f - 1.96f * u01(v[px::F2_RESO]);
    const int t = v[px::F2_TYPE];
    const C h = svf(f / fc, k, t == 2 ? 1 : t == 3 ? 2 : 0);
    return t == 4 ? mul(h, h) : h;
}
int dbY(C h) {
    const float m = sqrtf(h.re * h.re + h.im * h.im), db = 20.0f * log10f(m > 1e-4f ? m : 1e-4f);
    return iround(clampf((float)(kTop + 130) - db * 4.6f, (float)(kTop + 40), (float)kBase));
}
// The first filter page as a scene, on the bay's ice: the curve is a ridge of light, and what the other knobs do to it stands round it.
//   ENV      the dotted ridge: where a hit throws it open (or shut; while playing, the curve goes there itself), and the pennant on the pole; DECAY the pole its lantern hangs from: how long until it is back
//   VEL>CUT  the faint ridge, and the small lantern where a soft hit has the cutoff
//   KEYTRACK the lamps on the ice: where five notes, an octave apart, have it
//   DRIVE    the harmonics it adds, standing on the curve, and the hut's smoke
int xOfHz(float hz) { return iround(logf(hz / 20.0f) / logf(1000.0f) * (float)kWidth); }
void ridge(Canvas& cv, const int16_t* v, float oct, int gap, uint32_t c) {   // dots along the curve for a cutoff `oct`
    const float fc = cutHz(oct);
    for (int x = gap / 2; x < kWidth; x += gap) cv.fill(x, dbY(one(v, 20.0f * powf(1000.0f, (float)x / (float)kWidth), fc)), kPx, kPx, c);
}
void bayFace(Canvas& cv, const int16_t* v, float base, bool playing) {
    constexpr int kIce = 402;
    constexpr uint32_t kSteel = 0x8ab0c4, kLamp = 0xf0c070;
    const float open = 7.0f * u01(v[px::FENV]);
    if (v[px::FENV] && !playing) ridge(cv, v, base + open, 12, 0xc8d8e4);
    if (v[px::VEL_CUT]) {   // half as hard: 3 octaves at the top, times a half
        const float soft = base - 1.5f * u01(v[px::VEL_CUT]);
        if (!playing) ridge(cv, v, soft, 18, kSteel);
        const int x = xOfHz(cutHz(soft));
        cv.fill(x - 3, kIce - 15, 6, 9, mix(kLamp, kNight, 130));
        cv.fill(x - 1, kIce - 6, kPx, 6, kSteel);
    }
    for (int k = -2; k <= 2; ++k) {   // count-ok: five notes, C2 to C6
        const int x = xOfHz(cutHz(base + u01(v[px::KEYTRK]) * (float)k));
        cv.fill(x - 3, kIce + 6 + (k + 2) * 3, 7, kPx, k ? kLamp : kInk);
    }
    const float ms = (float)v[px::FDECAY];   // the lantern, on its pole at the cutoff
    const int tall = 24 + iround(12.0f * scenes::root4(ms)), at = xOfHz(cutHz(base)), x = at < 24 ? 24 : at > kWidth - 24 ? kWidth - 24 : at;
    const int sway = iround(9.0f * sinf(4.0f * scenes::turns(ms))), dip = iround(5.0f * cosf(4.0f * scenes::turns(ms)));
    cv.fill(x - 1, kIce - tall, kPx, tall, kSteel);
    cv.fill(sway < 0 ? x + sway : x, kIce - tall, (sway < 0 ? -sway : sway) + 1, kPx, kSteel);
    cv.fill(x + sway - 6, kIce - tall + 9 + dip, 12, 15, kLamp);
    cv.fill(x + sway - 3, kIce - tall + 12 + dip, 6, 9, kHot);
    const float flag = 0.055f * (float)v[px::FENV];   // px: which way ENV throws it and how far, past 20 kHz too
    for (int k = 0; k < 3; ++k) {   // count-ok: a pennant in three rows
        const int len = iround(fabsf(flag) * (1.0f - 0.3f * (float)k));
        cv.fill(flag < 0.0f ? x - len : x, kIce - tall - 12 + k * kPx, len, kPx, 0xd8683c);
    }
    cv.fill(x - 1, kIce - tall - 12, kPx, 12, kSteel);
}
void puffs(Canvas& cv, const int16_t* v) {   // DRIVE: the hut's chimney
    constexpr int kPuffs = 7;
    for (int i = 0; i < kPuffs; ++i) {
        const int size = (v[px::DRIVE] / 8 + i) / kPuffs;   // each click grows one of them
        if (size > 0) scenes::round(cv, 861 + i * 6 - (i & 1) * 9, 336 - i * 21, 2.0f + (float)size, 2.0f + 0.8f * (float)size, 0x70808e);
    }
}
// Filter 2's own two: the dotted curve is where a hit throws it (ENV), and the posts are where five notes, an octave apart, have it, middle C the
// tallest (KEY TRACK).
void secondMarks(Canvas& cv, const int16_t* v, float oct2, bool playing) {
    if (v[px::F2_ENV] && !playing) {
        const float fc = cutHz(oct2 + 7.0f * (u01(v[px::FENV]) + u01(v[px::F2_ENV])));
        for (int x = 6; x < kWidth; x += 12) cv.fill(x, dbY(two(v, 20.0f * powf(1000.0f, (float)x / (float)kWidth), fc)), kPx, kPx, kTwo);
    }
    for (int k = -2; k <= 2; ++k) {   // count-ok: C2 to C6
        const int tall = k ? 21 : 36;
        cv.fill(xOfHz(cutHz(oct2 + (u01(v[px::KEYTRK]) + u01(v[px::F2_KEYT])) * (float)k)) - 1, kBase + 6 - tall, 2 * kPx, tall, k ? kTwo : kInk);
    }
}
void filterFace(Canvas& cv, const PrismFaceIn& in, bool second) {
    const int16_t* v = in.v;
    // the filter's envelope opens it with each note, by ENV's seven octaves at the top
    const float env = in.playing ? scenes::seenFall((float)in.ageMs, (float)v[px::FDECAY]) : 0.0f;
    const float base = 9.965784f * u01(v[px::CUTOFF]), oct1 = base + 7.0f * u01(v[px::FENV]) * env;
    auto stepped = [](float oct) { return cutHz((float)iround(oct * 24.0f) / 24.0f); };   // half semitones: a slow fall doesn't redraw every frame
    const float fc1 = stepped(oct1);
    const bool on2 = v[px::F2_TYPE] > 0;
    const float fc2 = stepped(oct1 + (float)v[px::F2_CUT] / 120.0f + 7.0f * u01(v[px::F2_ENV]) * env);
    const bool par = v[px::F2_ROUTE] > 0;
    int16_t *const ys = gColumns.a, *const y1 = gColumns.b;
    for (int i = 0; i < kCols; ++i) {
        const float f = 20.0f * powf(1000.0f, (float)i / (float)kCols);
        C a = one(v, f, fc1), h = a;
        if (on2) {
            const C b = two(v, f, fc2);
            const float g1 = 1.0f - u01(v[px::F2_BAL]);
            h = par ? C{a.re * g1 + b.re, a.im * g1 + b.im} : mul(a, b);
            if (second) a = b;   // the thin curve: the other filter alone
        }
        const int16_t yh = (int16_t)dbY(h), ya = (int16_t)dbY(a);
        for (int j = 0; j < kPx; ++j) { ys[i * kPx + j] = yh; y1[i * kPx + j] = ya; }
    }
    constexpr float kNote = 110.0f;   // A2: a note whose harmonics fill the picture
    const scenes::Passing light(xOfHz(kNote), in.ageMs, level(in));   // the note on its way through, from its fundamental up
    // the sound's harmonics standing in the filter, lit as high as they get through, and brighter as the note passes them
    constexpr int kHarmonics = 48, kStep = 2 * kPx, kTall = 250;   // to 5 kHz, where a bar still has an art pixel to itself
    const uint32_t key = keyOf(in, 3);
    if (!second && gWaves.key != key) {   // their levels, kept as bar steps in the second wave's room
        gWaves.key = key;
        play(v, kFull, in.banks, 1.0f, gWaves.a);
        for (int n = 1; n <= kHarmonics; ++n) {
            const float c = 2.0f * cosf(6.2831853f * (float)n / 160.0f);   // Goertzel over the wave's two cycles of 160 columns
            float s1 = 0.0f, s2 = 0.0f;
            for (int i = 0; i < kCols; ++i) { const float s = (float)gWaves.a.y[i] + c * s1 - s2; s2 = s1; s1 = s; }
            const float m = sqrtf(fabsf(s1 * s1 + s2 * s2 - c * s1 * s2)) / (127.0f * (float)kCols * 0.5f);
            gWaves.b.y[n - 1] = (int8_t)(iround(clampf(200.0f + 92.0f * log10f(m > 1e-4f ? m : 1e-4f), 0.0f, (float)kTall)) / kStep);   // 4.6 px a dB, the curve's scale
        }
    }
    if (!second) {
        constexpr int kNotch = 3 * kStep;   // a bar goes up and down by this much, so a small move of the curve redraws few of them
        for (int n = 1; n <= kHarmonics; ++n) {
            const int x = art::snap(iround(logf(kNote * (float)n / 20.0f) / logf(1000.0f) * (float)kWidth));
            const int full = gWaves.b.y[n - 1] * kStep, thru = full - (ys[x] - (kTop + 130)) / kNotch * kNotch;
            if (full <= 0) continue;
            cv.fill(x, kBase - full, kStep, full, 0x24384c);
            const int lit = thru < kTall ? thru : kTall;
            if (lit > 0) cv.fill(x, kBase - lit, kStep, lit, light.lights(x) ? mix(in.acc, kHot, 170) : mix(in.acc, kNight, 150));
        }
    }
    if (!second) bayFace(cv, v, base, in.playing);
    else if (on2) secondMarks(cv, v, base + (float)v[px::F2_CUT] / 120.0f, in.playing);
    if (on2 || second) cv.curve(0, y1, kWidth, 2, second && on2 ? kTwo : kOff);
    cv.curve(0, ys, kWidth, 4, in.acc);
    light.draw(cv, ys, kBase, kHot);
    constexpr int kAdded = 14;
    for (int n = 0; n < kAdded && !second; ++n) {
        const int h = (v[px::DRIVE] / 4 + n) / kAdded, x = 90 + n * 60;   // each click but a few raises one of them
        if (h > 0) cv.fill(x, ys[x] - h, kPx, h, kHot);
    }
    if (!second) puffs(cv, v);   // (last: they take the curve's columns)
    if (!second && !on2) return;   // the curve and CUTOFF's own capsule say the rest
    int x = 24;
    app::Text t;
    if (second && !on2) {
        legend(cv, x, "FILTER 1 ALONE: TURN TYPE TO ADD FILTER 2", in.acc);
        return;
    }
    legend(cv, x, par ? "BOTH, SIDE BY SIDE" : "BOTH, ONE INTO THE OTHER", in.acc);
    legend(cv, x, second ? "FILTER 2" : "FILTER 1", second ? kTwo : kOff);
    if (!second) return;
    t.num(iround(fc2)).add(" Hz");
    line(cv, kWidth - 24, t.c_str(), kDim, Align::Right);
}

// ---- AMP: the note's shape over time, a bead on it where the last note is now; under it, the band the two cuts leave
void ampFace(Canvas& cv, const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float a = (float)v[px::ATTACK], d = (float)v[px::DECAY], r = (float)v[px::RELEASE], s = u01(v[px::SUSTAIN]);
    const bool ring = v[px::SUSTAIN] <= 0 && !v[px::GATE];   // no release: the decay is the whole note
    const float hold = ring ? a + d : a + d * 0.6f + 200.0f, total = hold + (ring ? 0.0f : r * 0.7f);
    const int floorY = kBase - 42, ceilY = kTop + 48;
    auto at = [&](float t) {
        if (t < a) {
            const float q = t / a;
            return v[px::ATK_CURVE] > 0 ? 1.3f * (1.0f - powf(1.0f - 1.0f / 1.3f, q)) : q;
        }
        const float x = s + (1.0f - s) * expf(-6.9078f * (t - a) / d);
        if (ring || t < hold) return x;
        return (s + (1.0f - s) * expf(-6.9078f * (hold - a) / d)) * expf(-6.9078f * (t - hold) / r);
    };
    auto yOf = [&](float e) { return floorY - art::snap(iround(powf(clampf(e, 0.0f, 1.0f), 0.6f) * (float)(floorY - ceilY))); };
    constexpr int x0 = 24, w = kWidth - 2 * x0;
    int16_t* const ys = gColumns.a;
    for (int x = 0; x < w; ++x) ys[x] = (int16_t)yOf(at((float)(x / kPx * kPx) * total / (float)w));
    cv.curve(x0, ys, w, 4, in.acc, floorY, in.acc, 0x26);
    if (!ring) {
        const int hx = x0 + iround(hold / total * (float)w);
        art::dots(cv, hx, ceilY, hx, floorY, 12, kDim);
        const bool left = hx + 9 + Canvas::measure(F::kDisplay600_16, "KEY UP") > kWidth - x0;   // over the line, on the side with room
        cv.text(F::kDisplay600_16, left ? hx - 4 : hx + 4, ceilY - 25, "KEY UP", kDim, left ? Align::Right : Align::Left);
    }
    if (in.playing && (float)in.ageMs < total) {
        const int bx = (int)((float)in.ageMs / total * (float)w) / 6 * 6;
        art::disc(cv, x0 + bx, ys[bx < w ? bx : w - 1], 9, kHot);
    }
    // 20 Hz .. 20 kHz
    auto fx = [&](int hz) { return x0 + art::snap(iround(logf((float)(hz < 20 ? 20 : hz) / 20.0f) / logf(1000.0f) * (float)w)); };
    const int lo = v[px::LOW_CUT] > 20 ? fx(v[px::LOW_CUT]) : x0, hi = v[px::HI_CUT] > 0 ? fx(v[px::HI_CUT]) : x0 + w;
    const int by = kBase - 18;
    cv.fill(x0, by, w, 12, 0x2e2721);
    if (hi > lo) cv.fill(lo, by, hi - lo, 12, kSubC);
    if (v[px::LOW_CUT] > 0) cv.fill(lo, by - 15, kPx, 27, kInk);   // a cut that is on stands up as a post
    if (v[px::HI_CUT] > 0) cv.fill(hi - kPx, by - 15, kPx, 27, kInk);
    line(cv, x0, "THE BAND THE CUTS LET INTO THE FILTER", kDim);
}

// ---- MOD: two seconds of the LFO, as tall as its depth, a bead riding it from the note. FREE: the note finds it anywhere, so the wave starts off its
// beginning. Under it, TIMBRE's travel: from where the knob stands, ENV>TIMBRE throws it along the upper bar and a hit half as hard starts it down the lower.
void modFace(Canvas& cv, const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float hz = 0.01f * (float)v[px::LFO_RATE], depth = u01(v[px::LFO_DEPTH]);
    constexpr float kSecs = 2.0f;
    constexpr int x0 = 24, w = 672;
    const float from = v[px::LFO_FREE] ? 0.35f : 0.0f;
    auto wave = [&](float c) {
        c += from;
        const float p = c - floorf(c);
        switch (v[px::LFO_SHAPE]) {
            case px::kTri: { const float q = p < 0.75f ? p : p - 1.0f; return 1.0f - 4.0f * fabsf(q - 0.25f); }
            case px::kSquare: return p < 0.5f ? 1.0f : -1.0f;
            case px::kSaw: return 2.0f * p - 1.0f;
            case px::kHold: { uint32_t n = (uint32_t)(int)floorf(c) * 2654435761u; n ^= n >> 15; return (float)(n & 1023u) / 511.5f - 1.0f; }
            default: return sinf(6.2831853f * p);
        }
    };
    int16_t* const ys = gColumns.a;
    const float show = depth > 0.0f ? 0.12f + 0.88f * depth : 0.5f;
    for (int x = 0; x < w; ++x) ys[x] = (int16_t)(kMid - art::snap(iround(wave((float)(x / kPx * kPx) / (float)w * kSecs * hz) * show * (float)kAmp)));
    cv.fill(x0, kMid, w, 1, kRule);
    cv.curve(x0, ys, w, 4, depth > 0.0f ? in.acc : kOff);
    if (in.sounding && depth > 0.0f) {
        const int bx = (int)((float)(in.ageMs % 2000u) * 0.001f / kSecs * (float)w) / 6 * 6;
        art::disc(cv, x0 + bx, ys[bx], 9, kHot);
    }
    constexpr int kRailX = x0 + 84, kRailW = x0 + w - kRailX, kRailY = kBase - 9;
    const float timb = u01(v[px::TIMBRE]);
    auto railX = [&](float t) { return kRailX + iround(clampf(t, 0.0f, 1.0f) * (float)kRailW); };
    auto bar = [&](float to, int y, uint32_t c) {
        const int a = railX(timb), b = railX(to);
        if (a != b) cv.fill(a < b ? a : b, y, a < b ? b - a : a - b, 6, c);
    };
    cv.text(F::kDisplay600_16, x0, kRailY - 10, "TIMBRE", kDim);
    cv.fill(kRailX, kRailY, kRailW, 1, kOff);
    bar(timb + u01(v[px::ENV_TIMB]), kRailY - 9, in.acc);
    bar(timb - 0.5f * u01(v[px::VEL_TIMB]), kRailY + 4, kTwo);
    cv.fill(railX(timb) - 1, kRailY - 9, kPx, 19, kInk);
    // what it moves: a jack each, the lead patched into one
    const core::ParamDef& dest = px::kDesc.params[px::LFO_DEST];
    const int jx = 768;
    for (int i = 0; i < px::kLfoDests; ++i) {
        const int y = kTop + 60 + i * 57;
        const bool on = i == v[px::LFO_DEST] && depth > 0.0f;
        art::disc(cv, jx, y, 15, on ? in.acc : 0x3a3129);
        art::disc(cv, jx, y, 6, 0x0f0b08);
        cv.text(F::kDisplay600_16, jx + 30, y - 10, dest.list[i], on ? kInk : kDim);
        if (i == v[px::LFO_DEST]) art::dots(cv, x0 + w + 6, kMid, jx - 15, y, 9, on ? in.acc : kOff);
    }
    app::Text t;
    if (depth > 0.0f) t.add(v[px::LFO_FREE] ? "RUNS FREE, NOTES DON'T RESTART IT" : "STARTS AGAIN WITH EACH NOTE");
    else t.add("LFO AT REST: TURN DEPTH UP");
    line(cv, x0, t.c_str(), kDim);
}

void gritFace(Canvas& cv, const PrismFaceIn& in) {
    const uint32_t key = keyOf(in, 4);
    if (gWaves.key != key) {
        gWaves.key = key;
        play(in.v, kClean, in.banks, 1.0f, gWaves.b);
        play(in.v, kFull, in.banks, 1.0f, gWaves.a);
    }
    cv.fill(0, kMid, kWidth, 1, kRule);
    trace(cv, gWaves.b, 1.0f, kOff, 3);
    struck(cv, gWaves.a, in);
    int x = 24;
    legend(cv, x, "AFTER THE GRIT", in.acc);
    legend(cv, x, "BEFORE", kOff);
}

}  // namespace

void drawPrismFace(Canvas& cv, const engines::PageDef& page, const PrismFaceIn& in) {
    switch (page.knob[0]) {   // a page is known by its first knob
        case px::MODEL: lightsFace(cv, in); break;
        case px::O2_SHAPE: osc2Face(cv, in); break;
        case px::TUNE: voiceFace(cv, in); break;
        case px::CUTOFF: filterFace(cv, in, false); break;
        case px::F2_TYPE: filterFace(cv, in, true); break;
        case px::ATTACK: ampFace(cv, in); break;
        case px::LFO_RATE: modFace(cv, in); break;
        case px::BITS: gritFace(cv, in); break;
        default: break;
    }
    const uint8_t p = in.turning >= 0 && in.turning < cap::kPageKnobs ? page.knob[in.turning] : engines::kNoParam;
    if (const char* why = p < px::kParams ? px::needs(in.v, p) : nullptr) {
        app::Text t;
        t.add("NEEDS ").add(why);
        cv.text(F::kDisplay600_16, kWidth - 24, 95, t.c_str(), in.acc, Align::Right);
    }
}

}  // namespace gfx
