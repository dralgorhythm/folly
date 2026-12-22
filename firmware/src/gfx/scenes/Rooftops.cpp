// STRING's scene: a washing line over the rooftops, and the bird that plucks it by taking off.
//   TUNE      where the right post stands: a low string is a long one
//   POSITION  where the bird sits: the middle of the line, to beside the post
//   DECAY     how far it flies before it is back; the line swings until then
//   DAMP      the washing: the longer the wet sheet, the duller the ring
//   TUBE      a pipe pushed along the line from the left, until it is all pipe
//   HARDNESS  the bird: plump and soft, to small and hard
//   NOISE     the feathers it sheds, and BURST how far they fall
//   VEL HARD  the second bird is the same pluck played softly: the further off, the softer
// The dots are the way it will fly, so every knob shows without a note.
#include <math.h>

#include "engines/String.h"
#include "gfx/ArtPixel.h"
#include "gfx/scenes/Scene.h"

namespace gfx {
namespace scenes {
namespace {

namespace st = engines::string;
using art::kPx;

// Where tools/art/rooftops.py paints the left post and the parapet, in page pixels.
constexpr int kPost = 108, kLineY = 234, kWall = 393, kShortest = 300, kLongest = 740;
constexpr uint32_t kWire = 0xe8cfae, kLit = 0xfff6e6, kDark = 0x1a1222, kSheet = 0xeadfc8, kSheetShade = 0xb9a892, kPipe = 0x8c9a86, kPipeLit = 0xc4ceb4, kPipeDark = 0x4a5650;
constexpr uint32_t kWood = 0x5a4030, kWoodLit = 0xa07a50, kSky = 0x4a2c58;
constexpr int kSwing = 30, kPipeR = 12;         // px the line swings at the pluck; half the pipe's width
constexpr int kFlyLo = 300, kFlyHi = 3000;      // ms a flight takes: DECAY's own time between these
constexpr int kFeathers = 8, kPathDots = 9;
constexpr float kPi = 3.14159265f;

int nearest(float v) { return (int)floorf(v + 0.5f); }
float root4(float v) { return sqrtf(sqrtf(v)); }   // a long time next to a short one, both to be seen

// A filled round, `rx` by `ry`, its edge to the screen pixel and its columns an art pixel wide.
void round(Canvas& cv, int cx, int cy, float rx, float ry, uint32_t c) {
    constexpr int kHalf = 36;
    int16_t lo[2 * kHalf] = {}, hi[2 * kHalf] = {};
    const uint8_t pick[2 * kHalf] = {};
    for (int i = 0; i < kHalf; ++i) {
        const float x = (float)(i / kPx * kPx + kPx / 2) / rx;
        const int h = x < 1.0f ? nearest(ry * sqrtf(1.0f - x * x)) : 0;
        lo[kHalf + i] = lo[kHalf - 1 - i] = (int16_t)(cy - h);
        hi[kHalf + i] = hi[kHalf - 1 - i] = (int16_t)(cy + h);
    }
    cv.columns(cx - kHalf, lo, hi, pick, 2 * kHalf, c, c);
}

// A bird with its feet at (x, y), its body `r` round; `wings`: 0 folded, 1 up, -1 down.
void bird(Canvas& cv, int x, int y, float r, int wings, uint32_t c, uint32_t shade) {
    const int ri = nearest(r), by = y - ri - kPx;
    if (wings == 0) for (int s = 0; s < 2; ++s) cv.fill(x - kPx + s * 2 * kPx, y - 2 * kPx, kPx - 1, 2 * kPx, kDark);   // count-ok: two legs
    for (int k = 0; k < 3; ++k) cv.fill(x + ri - kPx + k * 2 * kPx, by - kPx + k * kPx, 3 * kPx, 2 * kPx, shade);   // count-ok: the tail, stepping down and back
    round(cv, x, by, r * 1.12f, r, c);
    round(cv, x - nearest(r * 0.72f), by - nearest(r * 0.72f), r * 0.58f + 2.0f, r * 0.58f + 2.0f, c);
    const int hx = x - nearest(r * 0.72f), hy = by - nearest(r * 0.72f);
    cv.fill(hx - nearest(r * 0.58f) - 2 * kPx, hy, 2 * kPx, kPx, 0xf0b04a);
    cv.fill(hx - kPx, hy - kPx, kPx, kPx, kDark);
    if (wings == 0) round(cv, x + kPx, by, r * 0.62f, r * 0.42f, shade);
    else for (int k = 0; k < 4; ++k) cv.fill(x - kPx + k * kPx, by - (wings > 0 ? nearest(r * 0.5f) + (k + 1) * nearest(r * 0.4f) : -k * nearest(r * 0.4f)), nearest(r) - k * kPx > kPx ? nearest(r) - k * kPx : kPx, nearest(r * 0.4f) + 1, shade);   // count-ok: four feather rows
}

}  // namespace

void rooftops(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    const int16_t* v = in.v;
    const float decay = (float)v[st::DECAY], hard = (float)v[st::HARDNESS] * 0.001f;
    const int len = kLongest - (v[st::TUNE] - 240) * (kLongest - kShortest) / 840, right = kPost + len;
    const uint32_t hot = mix(lane, kLit, 190), shade = mix(lane, kDark, 150);
    const bool on = in.playing && in.ageMs < 60000u;
    const float age = on ? (float)in.ageMs : 0.0f;
    const float e = on ? expf(-6.9078f * age / decay) : 0.0f;   // how much of the ring is left
    // the line: a slow swing standing for the fast one, quicker for a high string
    const float wob = e * (float)kSwing * cosf(2.0f * kPi * age * 0.001f * (3.0f + 3.0f * (float)(v[st::TUNE] - 240) / 840.0f));
    const int pipe = v[st::TUBE] * len / 1000, free0 = kPost + pipe, freeLen = right - free0;
    const float shrink = (float)freeLen / (float)len;
    const float pickAt = (float)kPost + (float)len * (0.5f + 0.42f * (float)v[st::POSITION] * 0.001f);
    auto lineAt = [&](float x) {   // up to the pluck, down to the post, its corner rounded by the DAMP
        if (x <= (float)free0 || x >= (float)right) return 0.0f;
        const float p = pickAt > (float)free0 + 12.0f ? pickAt : (float)free0 + 12.0f;
        const float a = x < p ? (x - (float)free0) / (p - (float)free0) : ((float)right - x) / ((float)right - p);
        return wob * shrink * sinf(0.5f * kPi * (a > 1.0f ? 1.0f : a));
    };
    auto footing = [&](float x) { return kLineY + (x < (float)free0 ? -kPipeR : nearest(lineAt(x))); };
    // the right post
    cv.fill(right - 6, kLineY - 48, 12, kWall - kLineY + 48, kWood);
    cv.fill(right - 6, kLineY - 48, 3, kWall - kLineY + 48, kWoodLit);
    cv.fill(right - 21, kLineY - 39, 42, 6, kWood);
    cv.fill(right - 21, kLineY - 39, 42, 3, kWoodLit);
    cv.fill(right - 15, kWall - 9, 30, 9, kWood);
    if (freeLen > kPx) {
        int16_t ys[kWidth];
        for (int i = 0; i < freeLen; ++i) ys[i] = (int16_t)(kLineY + nearest(lineAt((float)(free0 + i / kPx * kPx + kPx / 2))));
        cv.curve(free0, ys, freeLen, kPx, on && e > 0.05f ? hot : kWire);
    }
    // the washing: a sheet with two pegs
    {
        const int x = kPost + len / 6, w = 66, h = 18 + v[st::DAMP] * 126 / 1000;
        const int a = footing((float)x), b = footing((float)(x + w));
        const int top = (a + b) / 2, sway = nearest(wob * 0.3f);
        cv.fill(x, top, w, h, kSheet);
        cv.fill(x + sway / 2, top + h * 2 / 3, w, h - h * 2 / 3, kSheet);
        cv.fill(x + w - 4 * kPx, top, 4 * kPx, h, kSheetShade);
        cv.fill(x + 6 * kPx, top + 2 * kPx, kPx, h > 5 * kPx ? h - 5 * kPx : kPx, kSheetShade);
        cv.fill(x, top + h - 2 * kPx, w, kPx, mix(lane, kSheet, 200));   // its hem in the lane's colour
        for (int s = 0; s < 2; ++s) cv.fill(x + 6 + s * (w - 18), top - 2 * kPx, 2 * kPx, 5 * kPx, kWoodLit);   // count-ok: two pegs
    }
    // the pipe over the line, its holes lit while it sounds
    if (pipe > 0) {
        cv.fill(kPost, kLineY - kPipeR, pipe, 2 * kPipeR, kPipe);
        cv.fill(kPost, kLineY - kPipeR, pipe, 2 * kPx, kPipeLit);
        cv.fill(kPost, kLineY + kPipeR - 2 * kPx, pipe, 2 * kPx, kPipeDark);
        cv.fill(free0 - 2 * kPx, kLineY - kPipeR - kPx, 2 * kPx, 2 * kPipeR + 2 * kPx, kPipeDark);
        const uint32_t glow = e > 0.5f ? hot : e > 0.15f ? mix(hot, kPipeDark, 130) : kPipeDark;
        for (int x = kPost + 48; x < free0 - 24; x += 60) cv.fill(x, kLineY - kPx, 4 * kPx, 2 * kPx, glow);
    }
    // the birds: the second one first, it stands behind
    const float r = 26.0f - 17.0f * hard, soft = hard * (1.0f - 0.8f * (float)v[st::VEL_HARD] * 0.001f);
    const int apart = 54 + v[st::VEL_HARD] * 126 / 1000;
    const float bx = pickAt - (float)apart;
    bird(cv, nearest(bx), footing(bx), 26.0f - 17.0f * soft, 0, mix(lane, kSky, 120), mix(shade, kSky, 120));
    // the first: off with the hit and back when the note is over, along the dots
    const float up = 38.0f + 82.0f * root4(decay * 0.0001f), over = -30.0f - 130.0f * decay * 0.0001f;
    const int feet = footing(pickAt);
    auto along = [&](float u, int& x, int& y) {   // out and back over one hop
        x = nearest(pickAt + over * (1.0f - cosf(kPi * u)) * 0.5f);
        y = kLineY - nearest(up * sinf(0.5f * kPi * u) );
    };
    for (int k = 1; k <= kPathDots; ++k) {
        int x, y;
        along((float)k / (float)kPathDots, x, y);
        cv.fill(x, y - kPx, kPx, kPx, kWire, 150);
    }
    const float fly = decay < (float)kFlyLo ? (float)kFlyLo : decay > (float)kFlyHi ? (float)kFlyHi : decay;
    int x = nearest(pickAt), y = feet, wings = 0;
    if (on && age < fly) {
        const float u = age / fly;
        along(u < 0.4f ? sinf(0.5f * kPi * u / 0.4f) : cosf(0.5f * kPi * (u - 0.4f) / 0.6f), x, y);
        wings = (int)(age / 100.0f) & 1 ? -1 : 1;
    }
    bird(cv, x, y, r, wings, on && age < 90.0f ? hot : lane, shade);
    // the feathers: where they will have come down to, and on a hit falling there
    if (v[st::NOISE] > 0) {
        const float reach = 24.0f + 102.0f * root4((float)v[st::BURST] * 0.002f), turn = (float)v[st::BURST] * 0.004f;
        const float fall = on && age < 700.0f ? 1.0f - (1.0f - age / 700.0f) * (1.0f - age / 700.0f) : 1.0f;
        for (int k = 0; k < kFeathers; ++k) {
            const int size = kPx + (v[st::NOISE] * 128 / 1000 + k) / kFeathers;   // each click grows one of them
            const float d = reach * (float)(k + 2) / (float)(kFeathers + 1) * fall;
            const float drift = 16.0f * sinf(turn + 2.4f * (float)k + 3.0f * fall);
            cv.fill(nearest(pickAt + drift) + kPx, kLineY + kPx + nearest(d), size, kPx, on && age < 700.0f ? hot : mix(lane, kSky, 170));
        }
    }
}

}  // namespace scenes
}  // namespace gfx
