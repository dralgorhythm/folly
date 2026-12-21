#include "gfx/HitFace.h"

#include <math.h>
#include <string.h>

#include "app/Fmt.h"
#include "engines/Drum.h"
#include "engines/Exciter.h"
#include "engines/Fm.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Registry.h"
#include "engines/String.h"
#include "gfx/ArtPixel.h"
#include "gfx/WaveScratch.h"
#include "gfx/fonts/Fonts.h"

namespace gfx {
namespace {

namespace F = fonts;
namespace u = core::unit;
namespace dr = engines::drum;
namespace me = engines::metal;
namespace mo = engines::modal;
namespace fm = engines::fm;
namespace st = engines::string;
using art::kPx;

constexpr uint32_t kDim = 0x8a7e6e, kRule = 0x241e19, kHot = 0xfff6e6, kTwo = 0x5cb8b0;
constexpr int kTop = 87, kH = 366, kFoot = kTop + kH - 30;
constexpr float kRate = 48000.0f;
constexpr int kSeg = 16;            // the most render() takes
constexpr int kRowCols = kWaveCols / 2;   // a drawn hit is a bar two art pixels wide, so its low and high ends fill one Wave
constexpr int kNone = 0xFF, kWhole = 0, kExcite = 1, kMostMs = 600, kSlowMs = 250, kHead = 6;   // the longest hit played for a picture: at most a few ms of the main loop, when a knob moves

// What each page draws. A page with two layers plays the hit twice, each time with the other layer's level at 0.
struct Page {
    core::UnitId engine;
    uint8_t firstKnob;
    uint16_t ms;                 // the stretch of the hit on show; kWhole: until it has died away; kExcite: the strike alone
    uint8_t muteA, muteB;        // the parameters set to 0 to hear layer A alone, then B; kNone: one layer
    const char *a, *b;
};
constexpr Page kPages[] = {
    {u::Drum, dr::A_SRC, 60, dr::B_LEVEL, dr::A_LEVEL, "LAYER A", "LAYER B"},   // near enough to see the pitch fall, cycle by cycle
    {u::Drum, dr::A_SHAPE, kWhole, dr::B_LEVEL, dr::A_LEVEL, "LAYER A", "LAYER B"},
    {u::Drum, dr::A_MOD, 60, dr::B_LEVEL, dr::A_LEVEL, "LAYER A", "LAYER B"},
    {u::Metal, me::SET, 16, kNone, kNone, "THE CLUSTER", nullptr},
    {u::Metal, me::LO_FREQ, kWhole, me::HI_LEVEL, me::LO_LEVEL, "LOW BAND", "HIGH BAND"},
    {u::Modal, mo::MATERIAL, kWhole, kNone, kNone, "THE RING", nullptr},
    {u::Fm, fm::RATIO, 24, kNone, kNone, "THE FIRST CYCLES", nullptr},
    {u::Fm, fm::TUNE, kWhole, kNone, kNone, "THE NOTE", nullptr},
};

struct Bars { float lo[kRowCols] = {}, hi[kRowCols] = {}; };
void widen(Bars& b, int at, int n, float y) {   // sample `at` of the n on show
    const int c = (int)((int64_t)at * kRowCols / n);
    if (y < b.lo[c]) b.lo[c] = y;
    if (y > b.hi[c]) b.hi[c] = y;
}
// The low ends, then the high, against `peak`; quiet parts are lifted (the 0.7 power), or a tail and a soft layer would be a flat line.
void keep(const Bars& b, float peak, float level, Wave& out) {
    const float k = 1.0f / peak;
    for (int i = 0; i < kRowCols; ++i) {
        out.y[i] = (int8_t)(-127.0f * level * powf(-b.lo[i] * k, 0.7f));
        out.y[kRowCols + i] = (int8_t)(127.0f * level * powf(b.hi[i] * k, 0.7f));
    }
}
float peakOf(const Bars& b) {
    float p = 1e-5f;
    for (int i = 0; i < kRowCols; ++i) p = fmaxf(p, fmaxf(b.hi[i], -b.lo[i]));
    return p;
}

// One hit of the patch, `ms` of it (kWhole: its own length, which it returns), with parameter `mute` at 0.
int play(const engines::EngineDesc& d, const int16_t* v, int ms, int mute, Bars& out) {
    int16_t e[cap::kSoundParams];
    memcpy(e, v, sizeof(int16_t) * d.nParams);
    if (mute != kNone) e[mute] = 0;
    alignas(8) uint8_t patch[cap::kPatchBytes], voice[cap::kVoiceBytes] = {};
    const engines::HitCtx ctx{kRate, nullptr, nullptr, nullptr};
    if (ms == kWhole) {   // its length with every layer in, so two layers share a scale
        d.compile(v, ctx, patch);
        const float t = d.tail(patch) * 600.0f;   // -60 dB is long past what a bar shows
        ms = t < 40.0f ? 40 : t > (float)kMostMs ? kMostMs : (int)t;
    }
    d.compile(e, ctx, patch);
    core::NoteEvent ev{};
    ev.note = 60; ev.vel = 127;   // gate 0: the engine decides
    d.start(voice, patch, ev, ctx);
    void* const voices[1] = {voice};
    engines::ModIn mod{};
    const int n = ms * (int)(kRate * 0.001f);
    for (int at = 0; at < n; at += kSeg) {
        float seg[kSeg] = {};
        const uint32_t alive = d.render(voices, 1, patch, mod, seg, nullptr, kSeg);
        mod.t += kSeg;
        for (int i = 0; i < kSeg; ++i) widen(out, at + i, n, seg[i]);
        if (!alive) break;
    }
    return ms;
}

// The strike alone (MODAL's and STRING's EXCITE, the same four knobs): the mallet's push, and the noise that comes with it.
int strike(const int16_t* v, Bars& push, Bars& noise) {
    namespace ex = engines::exciter;
    ex::Patch P;
    ex::State s{};
    ex::compile({v[mo::HARDNESS], v[mo::NOISE], v[mo::BURST], v[mo::VEL_HARD]}, kRate, P);
    ex::strike(s, P, 1.0f, 0.0f, 0, kRate);
    const int ms = v[mo::BURST] < 12 ? 12 : v[mo::BURST] > 120 ? 120 : v[mo::BURST];
    const int n = ms * (int)(kRate * 0.001f);
    for (int at = 0; at < n; at += kSeg) {
        float x[kSeg], y[kSeg];
        ex::State only = s;
        ex::fill(only, 1.0f, x, kSeg, 0.0f);   // the push alone, then the noise alone, from one strike
        ex::fill(s, 0.0f, y, kSeg, 1.0f);
        for (int i = 0; i < kSeg; ++i) { widen(push, at + i, n, x[i]); widen(noise, at + i, n, y[i]); }
    }
    return ms;
}
static_assert((int)mo::HARDNESS == (int)st::HARDNESS && (int)mo::NOISE == (int)st::NOISE && (int)mo::BURST == (int)st::BURST && (int)mo::VEL_HARD == (int)st::VEL_HARD,
              "MODAL and STRING list the exciter's knobs alike");

// A hit about its centre line, a bar every two art pixels, the bars under the head lit.
void bars(Canvas& cv, const Wave& w, int mid, int amp, int head, uint32_t c) {
    int16_t lo[kWidth], hi[kWidth];
    uint8_t pick[kWidth];
    constexpr int kBar = 2 * kPx;
    for (int i = 0; i < kRowCols; ++i) {
        const int top = mid - art::snap(w.y[kRowCols + i] * amp / 127), bot = mid - art::snap(w.y[i] * amp / 127);
        for (int j = 0; j < kBar; ++j) {
            const int x = i * kBar + j;
            const bool gap = j >= kBar - 1;   // a hairline between bars
            lo[x] = (int16_t)(gap ? mid : top);
            hi[x] = (int16_t)(gap ? mid : bot + kPx);
            pick[x] = i <= head && i > head - kHead;
        }
    }
    cv.columns(0, lo, hi, pick, kWidth, c, kHot);
}
void name(Canvas& cv, int y, const char* s, uint32_t c) {
    cv.fill(24, y + 4, 4 * kPx, 4 * kPx, c);
    cv.text(F::kDisplay600_16, 42, y, s, kDim);
}

void hits(Canvas& cv, const HitFaceIn& in, const Page& p) {
    const engines::EngineDesc* d = engines::find(in.engine);
    const bool two = p.b != nullptr;
    int n = 0;
    engines::paramsOf(in.engine, &n);
    const uint32_t key = waveKey(0x100u + p.firstKnob, in.v, n, (uint32_t)in.engine);
    static int16_t gMs = 0;   // the stretch the kept waves show
    if (gWaves.key != key) {
        gWaves.key = key;
        Bars a, b;
        if (p.ms != kExcite && d) {
            gMs = (int16_t)play(*d, in.v, p.ms, p.muteA, a);
            if (two) play(*d, in.v, gMs, p.muteB, b);
        } else {
            gMs = (int16_t)strike(in.v, a, b);
        }
        const float pa = peakOf(a), pb = peakOf(b), both = fmaxf(pa, pb);
        const bool strikes = p.ms == kExcite;   // the noise is far under the push and still heard: it stands as high as its knob
        keep(a, strikes ? pa : both, 1.0f, gWaves.a);
        keep(b, strikes ? pb : both, strikes ? (float)in.v[mo::NOISE] * 0.001f : 1.0f, gWaves.b);
    }
    const uint32_t sweep = gMs > kSlowMs ? (uint32_t)gMs : (uint32_t)kSlowMs;   // a stretch too short to follow runs in slow motion
    const int head = in.playing ? (in.ageMs < sweep ? (int)(in.ageMs * (uint32_t)kRowCols / sweep) : -1) : -1;
    const int midA = two ? kTop + 110 : kTop + 180, midB = kTop + 252, amp = two ? 66 : 126;
    cv.fill(0, midA, kWidth, 1, kRule);
    bars(cv, gWaves.a, midA, amp, head, in.acc);
    if (two) {
        cv.fill(0, midB, kWidth, 1, kRule);
        bars(cv, gWaves.b, midB, amp, head, kTwo);
        cv.text(F::kDisplay600_16, kWidth - 24, midA + amp - 12, p.a, in.acc, Align::Right);
        cv.text(F::kDisplay600_16, kWidth - 24, midB + amp - 12, p.b, kTwo, Align::Right);
    } else {
        name(cv, kFoot, p.a, in.acc);
    }
    app::Text t;
    t.num(gMs).add(" ms");
    cv.text(F::kDisplay600_16, kWidth - 24, kFoot, t.c_str(), kDim, Align::Right);
}

// STRING's BODY: the string held where POSITION plucks it, then swinging as long as DECAY rings; TUBE closes a pipe around it.
void stringFace(Canvas& cv, const HitFaceIn& in) {
    const int16_t* v = in.v;
    const int len = art::snap(300 + (1080 - v[st::TUNE]) * 540 / 840);   // a low string is a long one
    const int x0 = (kWidth - len) / 2, mid = kTop + 176;
    const int pick = len / 2 + v[st::POSITION] * (len / 2 - 24) / 1000;   // the middle to next to the bridge
    int swing = 84;   // the pluck, held, while nothing plays
    if (in.playing) {
        const float e = expf(-6.9078f * (float)in.ageMs / (float)v[st::DECAY]);
        swing = art::snap((int)(84.0f * e));
        if (in.ageMs / 66u & 1u) swing = -swing;
    }
    const int tube = v[st::TUBE] * 18 / 1000;   // the pipe's walls thicken as the string becomes one
    if (tube > 0) {
        cv.fill(x0, mid - 102 - tube, len, tube, 0x6b5a46);
        cv.fill(x0, mid + 102, len, tube, 0x6b5a46);
    }
    int16_t ys[kWidth];
    const float round = 1.0f + 2.0f * (float)v[st::DAMP] * 0.001f;   // DAMP takes the corner off
    for (int x = 0; x < len; ++x) {
        const int q = x / kPx * kPx;
        const float a = q < pick ? (float)q / (float)pick : (float)(len - q) / (float)(len - pick);
        ys[x] = (int16_t)(mid - art::snap((int)((float)swing * (1.0f - powf(1.0f - a, round)))));
    }
    for (int s = 0; s < 2; ++s) cv.fill(s ? x0 + len : x0 - 12, mid - 60, 12, 120, 0xcdbd9c);   // count-ok: the nut and the bridge
    cv.fill(x0, mid, len, 1, kRule);
    cv.curve(x0, ys, len, 4, in.playing && in.ageMs < 60 ? kHot : in.acc);
    art::disc(cv, x0 + pick, mid + 126, 9, kTwo);
    name(cv, kFoot, v[st::TUBE] > 500 ? "THE TUBE" : "THE STRING", in.acc);
    cv.text(F::kDisplay600_16, kWidth - 24, kFoot, "THE DOT IS WHERE IT IS STRUCK", kDim, Align::Right);
}

}  // namespace

bool drawHitFace(Canvas& cv, const engines::PageDef& page, const HitFaceIn& in) {
    if (in.engine == u::String && page.knob[0] == st::TUNE) { stringFace(cv, in); return true; }
    if ((in.engine == u::String || in.engine == u::Modal) && page.knob[0] == mo::HARDNESS) {
        hits(cv, in, Page{in.engine, mo::HARDNESS, kExcite, kNone, kNone, "THE MALLET", "ITS NOISE"});
        return true;
    }
    for (const Page& p : kPages)
        if (p.engine == in.engine && p.firstKnob == page.knob[0]) { hits(cv, in, p); return true; }
    return false;
}

}  // namespace gfx
