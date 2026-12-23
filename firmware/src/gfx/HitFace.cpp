#include "gfx/HitFace.h"

#include <math.h>
#include <string.h>

#include "app/Fmt.h"
#include "engines/Drum.h"
#include "engines/Registry.h"
#include "gfx/ArtPixel.h"
#include "gfx/WaveScratch.h"
#include "gfx/fonts/Fonts.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace {

namespace F = fonts;
namespace dr = engines::drum;
using art::kPx;

constexpr uint32_t kDim = 0xc8bca8, kRule = 0x241e19, kHot = 0xfff6e6, kTwo = 0x5cb8b0;
constexpr int kTop = 87, kH = 366, kFoot = kTop + kH - 30;
constexpr float kRate = 48000.0f;
constexpr int kSeg = 16;            // the most render() takes
constexpr int kRowCols = kWaveCols / 2;   // a drawn hit is a bar two art pixels wide, so its low and high ends fill one Wave
constexpr int kMs = 60, kSlowMs = 700, kHead = 6;   // near enough to see the pitch fall, cycle by cycle; the head runs over it in slow motion

struct Bars { float lo[kRowCols], hi[kRowCols]; };   // (starts at zero)
void widen(Bars& b, int at, int n, float y) {   // sample `at` of the n on show
    const int c = (int)((int64_t)at * kRowCols / n);
    if (y < b.lo[c]) b.lo[c] = y;
    if (y > b.hi[c]) b.hi[c] = y;
}
// The low ends, then the high, against `peak`; quiet parts are lifted (the 0.7 power), or a tail and a soft layer would be a flat line.
void keep(const Bars& b, float peak, Wave& out) {
    const float k = 1.0f / peak;
    for (int i = 0; i < kRowCols; ++i) {
        out.y[i] = (int8_t)(-127.0f * powf(-b.lo[i] * k, 0.7f));
        out.y[kRowCols + i] = (int8_t)(127.0f * powf(b.hi[i] * k, 0.7f));
    }
}
float peakOf(const Bars& b) {
    float p = 1e-5f;
    for (int i = 0; i < kRowCols; ++i) p = fmaxf(p, fmaxf(b.hi[i], -b.lo[i]));
    return p;
}

// One hit of the patch, kMs of it, with parameter `mute` at 0.
void play(const engines::EngineDesc& d, const int16_t* v, const app::SampleLib* lib, int mute, Bars& out) {
    int16_t e[cap::kSoundParams];
    memcpy(e, v, sizeof(int16_t) * d.nParams);
    e[mute] = 0;
    uint8_t *const patch = gPictureVoice.patch, *const voice = gPictureVoice.voice;
    memset(voice, 0, sizeof gPictureVoice.voice);
    const engines::HitCtx ctx{kRate, nullptr, lib, nullptr};
    d.compile(e, ctx, patch);
    core::NoteEvent ev{};
    ev.note = 60; ev.vel = 127;   // gate 0: the engine decides
    d.start(voice, patch, ev, ctx);
    void* const voices[1] = {voice};
    engines::ModIn mod{};
    const int n = kMs * (int)(kRate * 0.001f);
    for (int at = 0; at < n; at += kSeg) {
        float seg[kSeg] = {};
        const uint32_t alive = d.render(voices, 1, patch, mod, seg, nullptr, kSeg);
        mod.t += kSeg;
        for (int i = 0; i < kSeg; ++i) widen(out, at + i, n, seg[i]);
        if (!alive) break;
    }
}

// A hit about its centre line, a bar every two art pixels, the bars under the head lit.
void bars(Canvas& cv, const Wave& w, int mid, int amp, int head, uint32_t c) {
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    constexpr int kBar = 2 * kPx;
    for (int i = 0; i < kRowCols; ++i) {
        const int top = mid - w.y[kRowCols + i] * amp / 127, bot = mid - w.y[i] * amp / 127;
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

}  // namespace

bool drawHitFace(Canvas& cv, const engines::PageDef& page, const HitFaceIn& in) {
    const engines::EngineDesc* d = engines::find(in.engine);
    if (!d || in.engine != core::unit::Drum || page.knob[0] != dr::A_MOD) return false;
    const uint32_t key = waveKey(0x100u, in.v, d->nParams, (uint32_t)in.engine);
    if (gWaves.key != key) {
        gWaves.key = key;
        static Bars a, b;   // (2.5 KB: not on the stack, with an engine about to play)
        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        play(*d, in.v, in.samples, dr::B_LEVEL, a);
        play(*d, in.v, in.samples, dr::A_LEVEL, b);
        const float pa = peakOf(a), pb = peakOf(b), peak = fmaxf(pa, pb);   // (the quieter one is drawn nearer the louder than it is, or its knobs would move a flat line)
        keep(a, sqrtf(pa * peak), gWaves.a);
        keep(b, sqrtf(pb * peak), gWaves.b);
    }
    const int head = in.playing && in.ageMs < (uint32_t)kSlowMs ? (int)(in.ageMs * (uint32_t)kRowCols / (uint32_t)kSlowMs) : -1;
    constexpr int kMidA = kTop + 110, kMidB = kTop + 252, kAmp = 66;
    const int swells = kAmp - 12 + (int)(12.0f * (in.playing ? scenes::ringing(in.moves, 60.0f, 300.0f) : 1.0f));   // with each hit
    cv.fill(0, kMidA, kWidth, 1, kRule);
    bars(cv, gWaves.a, kMidA, swells, head, in.acc);
    cv.fill(0, kMidB, kWidth, 1, kRule);
    bars(cv, gWaves.b, kMidB, swells, head, kTwo);
    auto named = [&](int mid, const char* name, uint32_t c) {   // on a plate: the garden's stones are under it
        const int w = Canvas::measure(F::kDisplay600_16, name);
        cv.fill(kWidth - 24 - w - 9, mid + kAmp - 17, w + 18, 27, 0x0c0e18, 170, 6);
        cv.text(F::kDisplay600_16, kWidth - 24, mid + kAmp - 12, name, c, Align::Right);
    };
    named(kMidA, "LAYER A", in.acc);
    named(kMidB, "LAYER B", kTwo);
    auto moon = [&](int mid, int phase, uint32_t c) {   // PHASE: where in its cycle the layer starts, as the moon's quarters
        constexpr int kR = 39, kX = kWidth - 24 - kR;
        const float turn = 6.2831853f * (float)phase / 1000.0f;
        for (int y = -kR; y < kR; y += kPx) {
            const float half = sqrtf((float)(kR * kR) - ((float)y + 1.5f) * ((float)y + 1.5f)), edge = half * cosf(turn);
            const int full = scenes::nearest(half), a = scenes::nearest(phase < 500 ? edge : -half), b = scenes::nearest(phase < 500 ? half : -edge);
            cv.fill(kX - full, mid + y, 2 * full, kPx, 0x24303c);
            if (b > a) cv.fill(kX + a, mid + y, b - a, kPx, c);
        }
    };
    moon(kMidA, in.v[dr::A_PHASE], in.acc);
    moon(kMidB, in.v[dr::B_PHASE], kTwo);
    app::Text t;
    t.num(kMs).add(" ms");
    cv.text(F::kDisplay600_16, kWidth - 24, kFoot, t.c_str(), kDim, Align::Right);
    return true;
}

}  // namespace gfx
