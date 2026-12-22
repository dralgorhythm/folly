// STRING's scene: a washing line over the rooftops at dusk, and the bird that plucks it by taking off.
//   TUNE      how far off the right post stands, a cat on top of it: a low string is a long one
//   DECAY     how far the line swings, the pale bow round it, and how far the bird flies before it is back
//   POSITION  where the bird sits: the middle of the line, to beside the post. There the bow is widest
//   DAMP      the washing: the more of it hangs there, and the larger, the duller the ring
//   TUBE      a pipe pushed along the line from the left, until it is all pipe
//   HARDNESS  the bird: plump and soft, to small and hard
//   NOISE     the feathers it sheds, and BURST how far they fall
//   VEL HARD  the second bird is the same pluck played softly: the further off, the softer
// A hit sends the bird up and sets the line and all that hangs on it swinging. The place and its figures: tools/art/rooftops.py.
#include "engines/String.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace st = engines::string;

// Where tools/art/rooftops.py paints the left post and the parapet, in page pixels.
constexpr int kPost = 108, kLineY = 222, kWall = 393, kShortest = 330, kLongest = 770;
constexpr uint32_t kWire = 0xe8cfae, kLit = 0xfff6e6, kDark = 0x1a1222, kPipe = 0x8c9a86, kPipeLit = 0xc4ceb4, kPipeDark = 0x4a5650;
constexpr uint32_t kWood = 0x5a4030, kWoodLit = 0xa07a50, kSky = 0x4a2c58;
constexpr int kSwing = 36, kPipeR = 21, kFeathers = 14, kPathDots = 9, kWashing = 6;   // px the line swings at the pluck; half the pipe's width
constexpr int kFlyLo = 300, kFlyHi = 3000;      // ms a flight takes: DECAY's own time between these
constexpr Figure kPerched = {3, 5, 35, 26}, kWings[] = {{43, 1, 35, 26}, {83, 5, 35, 26}}, kCat = {203, 60, 12, 13};
constexpr int kFeet = 25;   // the row of the bird's feet
struct Cloth { Figure f; int peg; };   // how far in from its left its first peg is
constexpr Cloth kCloths[kWashing] = {{{1, 58, 37, 43}, 9}, {{42, 60, 27, 47}, 4}, {{78, 60, 14, 28}, 4}, {{112, 60, 32, 50}, 3}, {{92, 60, 14, 28}, 4}, {{146, 60, 35, 45}, 12}};

// A bird with its feet at (x, y), `size` of 256; `pose` -1 perched, else 0 or 1: its wings up, down.
void bird(Canvas& cv, const Backdrop& cast, int x, int y, int size, int pose, uint32_t c, uint32_t lit, int flip, int alpha = 255) {
    const Figure& f = pose < 0 ? kPerched : kWings[pose];
    cv.figure(x - (f.w * size >> 8) * kPx / 2, y - (kFeet * size >> 8) * kPx, f.w, f.h, cast, f.x, f.y, c, lit, flip, alpha, 0, 0, size);
}

}  // namespace

void rooftops(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const int16_t* v = in.v;
    const float decay = (float)v[st::DECAY], hard = (float)v[st::HARDNESS] * 0.001f;
    const Turn turn{in.turnMs, in.turnWay};
    const int len = kLongest - (v[st::TUNE] - 240) * (kLongest - kShortest) / 840, right = kPost + len;
    const uint32_t hot = mix(lane, kLit, 190), lit = mix(lane, kLit, 120);
    const bool on = in.playing && in.ageMs < 60000u;
    const float age = on ? (float)in.ageMs : 0.0f;
    const float e = on ? seenFall(age, decay) : 0.0f;   // how much of the ring is left
    // the line: a slow swing standing for the fast one, quicker for a high string. A knob's turn plucks it too
    const float quick = 3.0f + 3.0f * (float)(v[st::TUNE] - 240) / 840.0f;
    const float wob = e * (float)kSwing * cosf(2.0f * kPi * age * 0.001f * quick) + 20.0f * turn.spring();
    const int pipe = v[st::TUBE] * len / 1000, free0 = kPost + pipe, freeLen = right - free0;
    const float shrink = (float)freeLen / (float)len;
    const float pickAt = (float)kPost + (float)len * (0.5f + 0.42f * (float)v[st::POSITION] * 0.001f);
    const float peak = pickAt > (float)free0 + 12.0f ? pickAt : (float)free0 + 12.0f;
    auto bow = [&](float x) {   // 0..1: up to the pluck, down to the post
        if (x <= (float)free0 || x >= (float)right) return 0.0f;
        const float a = x < peak ? (x - (float)free0) / (peak - (float)free0) : ((float)right - x) / ((float)right - peak);
        return shrink * sinf(0.5f * kPi * (a > 1.0f ? 1.0f : a));
    };
    auto footing = [&](float x) { return kLineY + (x < (float)free0 ? -kPipeR : nearest(wob * bow(x))); };
    // the right post, and the cat that waits on it
    cv.fill(right - 6, kLineY - 48, 12, kWall - kLineY + 48, kWood);
    cv.fill(right - 6, kLineY - 48, 3, kWall - kLineY + 48, kWoodLit);
    cv.fill(right - 27, kLineY - 48, 54, 9, kWood);
    cv.fill(right - 27, kLineY - 48, 54, 3, kWoodLit);
    cv.fill(right - 15, kWall - 9, 30, 9, kWood);
    cv.figure(right - 27, kLineY - 48 - (kCat.h * 384 >> 8) * kPx, kCat.w, kCat.h, cast, kCat.x, kCat.y, lane, lit, 0, 255, 0, 0, 384);
    // the bow, over and under it: how far the line swings
    if (freeLen > 24) {
        const float wide = 6.0f + 66.0f * root4(decay * 0.0001f);
        int16_t *const up = gColumns.a, *const down = gColumns.b;
        for (int i = 0; i < freeLen; ++i) {
            const int d = nearest(wide * bow((float)(free0 + i / kPx * kPx + kPx / 2)));
            up[i] = (int16_t)(kLineY - d);
            down[i] = (int16_t)(kLineY + d);
        }
        cv.curve(free0, up, freeLen, kPx, mix(lane, kSky, on && e > 0.2f ? 190 : 120), kLineY, lane, 34);
        cv.curve(free0, down, freeLen, kPx, mix(lane, kSky, on && e > 0.2f ? 190 : 120));
    }
    // the washing, from the left post on, each piece pegged where the line is and blown to the side as it swings
    for (int k = kWashing - 1; k >= 0; --k) {
        const int grown = v[st::DAMP] * 5 * 26 / 1000 - ((k * 5) % kWashing) * 14;   // one after another, each growing on
        if (grown <= 0) continue;
        const Cloth& c = kCloths[k];
        const int size = 64 + (grown > 60 ? 60 : grown) * 128 / 60 + v[st::DAMP] * 80 / 1000;
        const float x = (float)kPost + 30.0f + (float)(len - 130) * (float)k / (float)kWashing;
        const int y = footing(x + 30.0f), blown = nearest((wob * 0.35f + 4.0f * turn.spring()) * (k & 1 ? 1.0f : 0.7f));
        cv.figure(nearest(x), y - 2 * kPx, c.f.w, 8, cast, c.f.x, c.f.y, lane, lit, 0, 255, 0, 0, size);
        cv.figure(nearest(x) + blown, y - 2 * kPx + (8 * size >> 8) * kPx, c.f.w, c.f.h - 8, cast, c.f.x, c.f.y + 8, lane, lit, 0, 255, 0, 0, size);
    }
    if (freeLen > kPx) {
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < freeLen; ++i) ys[i] = (int16_t)(kLineY + nearest(wob * bow((float)(free0 + i / kPx * kPx + kPx / 2))));
        cv.curve(free0, ys, freeLen, on && e > 0.3f ? 2 * kPx : kPx, on && e > 0.05f ? hot : kWire);
    }
    // the pipe over the line, its holes lit while it sounds
    if (pipe > 0) {
        cv.fill(kPost, kLineY - kPipeR, pipe, 2 * kPipeR, kPipe);
        cv.fill(kPost, kLineY - kPipeR, pipe, 3 * kPx, kPipeLit);
        cv.fill(kPost, kLineY + kPipeR - 3 * kPx, pipe, 3 * kPx, kPipeDark);
        cv.fill(free0 - 4 * kPx, kLineY - kPipeR - 2 * kPx, 4 * kPx, 2 * kPipeR + 4 * kPx, kPipeDark);
        cv.fill(free0 - 4 * kPx, kLineY - kPipeR - 2 * kPx, 4 * kPx, 3 * kPx, kPipeLit);
        const uint32_t glow = e > 0.5f ? hot : e > 0.15f ? mix(hot, kPipeDark, 130) : kPipeDark;
        for (int x = kPost + 48; x < free0 - 36; x += 60) round(cv, x, kLineY, 10.0f, 8.0f, glow);
    }
    // the birds: the second one first, it stands behind
    const float soft = hard * (1.0f - 0.8f * (float)v[st::VEL_HARD] * 0.001f);
    auto sizeOf = [](float h) { return nearest(330.0f - 215.0f * h); };
    const float bx = pickAt - 84.0f - (float)v[st::VEL_HARD] * 0.14f;
    bird(cv, cast, nearest(bx), footing(bx), sizeOf(soft) * 7 / 8, -1, mix(lane, kSky, 120), mix(lit, kSky, 130), Canvas::kMirror);
    // the first: off with the hit and back when the note is over, along the dots
    const float up = 34.0f + 74.0f * root4(decay * 0.0001f), over = -40.0f - 170.0f * decay * 0.0001f;
    auto along = [&](float u, int& x, int& y) {   // out and back over one hop
        x = nearest(pickAt + over * (1.0f - cosf(kPi * u)) * 0.5f);
        y = kLineY - nearest(up * sinf(0.5f * kPi * u));
    };
    for (int k = 1; k <= kPathDots; ++k) {
        int x, y;
        along((float)k / (float)kPathDots, x, y);
        cv.fill(x - 1, y - 2 * kPx, 2 * kPx, 2 * kPx, kWire, 60 + 18 * k);
    }
    const float fly = decay < (float)kFlyLo ? (float)kFlyLo : decay > (float)kFlyHi ? (float)kFlyHi : decay;
    int x = nearest(pickAt), y = footing(pickAt) - nearest(12.0f * (turn.spring() > 0.0f ? turn.spring() : 0.0f)), pose = -1, flip = 0;
    if (on && age < fly) {
        const float u = age / fly;
        along(u < 0.4f ? sinf(0.5f * kPi * u / 0.4f) : cosf(0.5f * kPi * (u - 0.4f) / 0.6f), x, y);
        pose = (int)(age / 85.0f) & 1;
        flip = u < 0.4f ? 0 : Canvas::kMirror;   // (it looks where it flies)
    }
    bird(cv, cast, x, y, sizeOf(hard), pose, lane, on && age < 90.0f ? kLit : lit, flip);
    // the feathers: where they will have come down to, and on a hit falling there
    if (v[st::NOISE] > 0) {
        const float reach = 30.0f + 120.0f * root4((float)v[st::BURST] * 0.002f), wind = (float)v[st::BURST] * 0.004f;
        const float fall = on && age < 700.0f ? 1.0f - (1.0f - age / 700.0f) * (1.0f - age / 700.0f) : 1.0f;
        for (int k = 0; k < kFeathers; ++k) {
            const int size = (v[st::NOISE] / 8 + k) / kFeathers;   // each click grows one of them
            if (size == 0) continue;
            const float d = reach * (float)(k + 2) / (float)(kFeathers + 1) * fall;
            const int fx = nearest(pickAt + 34.0f * sinf(wind + 2.4f * (float)k + 3.0f * fall)), fy = kLineY + 2 * kPx + nearest(d);
            const uint32_t c = on && age < 700.0f ? hot : k & 1 ? lit : lane;
            cv.fill(fx, fy, 2 * size + 6, 2 * kPx, c);
            cv.fill(fx + 2 * kPx, fy - kPx, 2 * size + 6, kPx, mix(c, kDark, 200));
        }
    }
}

}  // namespace scenes
}  // namespace gfx
