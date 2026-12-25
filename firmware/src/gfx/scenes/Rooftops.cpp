// STRING's scene: a washing line over the rooftops at dusk, and the birds that sit on it. The line is all that a hit moves at once; what stands on the
// line or hangs from it goes with it.
//   TUNE      how far off the right post stands: a low string is a long one. Milo sits on top of it
//   DECAY     how long the line swings, and how high the aerial stands that the bird flies off to
//   POSITION  where the bird sits: the middle of the line, to beside the post. There the line swings widest
//   DAMP      the washing: the more of it hangs there, and the larger, the duller the ring
//   TUBE      a pipe pushed along the line from the left, until it is all pipe
//   HARDNESS  the bird: plump and soft, to small and hard
//   NOISE     the feathers in the air, and BURST how far they drift before they are gone
//   VEL HARD  the second bird is the same pluck played softly: the further off, the softer
// Now and then a hit is too much for the bird: it flies up to the aerial, looks about and comes back, or shuffles along the line instead. Tiny, on
// the wall, sleeps through all of it. The place and its figures: tools/art/rooftops.py.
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
constexpr int kSwing = 15, kPipeR = 21, kFeathers = 14, kWashing = 6;   // px the line swings at the pluck; half the pipe's width
constexpr int kAerialX = 324;
constexpr Figure kPerched = {3, 5, 35, 26}, kWings[] = {{43, 1, 35, 26}, {83, 5, 35, 26}}, kMilo[] = {{197, 59, 22, 29}, {229, 59, 22, 29}, {257, 59, 26, 29}}, kTiny = {288, 65, 27, 20}, kAerial = {210, 94, 50, 15};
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
    const uint32_t ms = in.moves.runMs;
    const float decay = (float)v[st::DECAY], hard = (float)v[st::HARDNESS] * 0.001f;
    const Turn turn{in.turnMs, in.turnWay};
    const int len = kLongest - (v[st::TUNE] - 240) * (kLongest - kShortest) / 840, right = kPost + len;
    const uint32_t hot = mix(lane, kLit, 190), lit = mix(lane, kLit, 120);
    const float e = ringing(in.moves, 50.0f, decay < 700.0f ? 140.0f : decay * 0.2f);   // how much of the ring is left
    // the line: a slow swing standing for the fast one, quicker for a high string. Every hit adds its own; a knob's turn plucks it too
    const float quick = 2.0f * kPi * 0.001f * (2.0f + 1.2f * (float)(v[st::TUNE] - 240) / 840.0f);
    float wob = 14.0f * turn.spring() + (float)kSwing * shaken(in.moves, decay < 900.0f ? 900.0f : decay, quick);
    if (wob > 2.0f * (float)kSwing) wob = 2.0f * (float)kSwing;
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
    const Moves::Act& act = in.moves.slow;
    const int tail = act.ms < 1400u && act.n % 3 == 0 ? 2 : swaying(ms, 5200) > 0.6f;   // he bats at a bird now and then
    cv.figure(right - (tail == 2 ? 45 : 33), kLineY - 48 - kMilo[tail].h * kPx, kMilo[tail].w, kMilo[tail].h, cast, kMilo[tail].x, kMilo[tail].y, lane, lit);
    cv.figure(570, kWall - kTiny.h * kPx + 3, kTiny.w, kTiny.h, cast, kTiny.x, kTiny.y, lane, lit);
    // the aerial
    const int aerial = 252 - nearest(126.0f * root4(decay * 0.0001f));
    cv.fill(kAerialX - 1, aerial - 18, 2 * kPx, kWall - aerial + 18, kDark);
    cv.figure(kAerialX - kAerial.w * kPx / 2, aerial - 6, kAerial.w, kAerial.h, cast, kAerial.x, kAerial.y, lane, lit);
    for (int k = -1; k <= 1; k += 2) {   // count-ok: the two cups of the wind wheel on it, further round with a longer ring
        const float a = 5.0f * turns(decay) + 0.6f * swaying(ms, 5200);
        cv.fill(kAerialX + nearest(21.0f * (float)k * cosf(a)) - 4, aerial - 24 + nearest(5.0f * (float)k * sinf(a)), 9, 9, k > 0 ? lit : kDark);
    }
    // the washing, from the left post on, each piece pegged where the line is and blown to the side as it swings
    for (int k = kWashing - 1; k >= 0; --k) {
        const int grown = v[st::DAMP] * 5 * 20 / 1000 - ((k * 5) % kWashing) * 14;   // one after another, each growing on
        if (grown <= 0) continue;
        const Cloth& c = kCloths[k];
        const int size = 64 + (grown > 60 ? 60 : grown) * 128 / 60 + v[st::DAMP] * 52 / 1000;
        const float x = (float)kPost + 30.0f + (float)(len - 130) * (float)k / (float)kWashing;
        const int y = footing(x + 30.0f), blown = nearest(3.0f * swaying(ms, 3400, 0.8f * (float)k) + 9.0f * turn.spring() + 7.0f * shaken(in.moves, 900.0f, 0.007f, 60.0f + 45.0f * (float)k));   // the hems follow the line a moment later, one after another
        cv.figure(nearest(x), y - 2 * kPx, c.f.w, 8, cast, c.f.x, c.f.y, lane, lit, 0, 255, 0, 0, size);
        cv.figure(nearest(x) + blown, y - 2 * kPx + (8 * size >> 8) * kPx, c.f.w, c.f.h - 8, cast, c.f.x, c.f.y + 8, lane, lit, 0, 255, 0, 0, size);
    }
    if (freeLen > kPx) {
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < freeLen; ++i) ys[i] = (int16_t)(kLineY + nearest(wob * bow((float)(free0 + i / kPx * kPx + kPx / 2))));
        cv.curve(free0, ys, freeLen, 2 * kPx, mix(hot, kWire, nearest(255.0f * e)));
    }
    // the pipe over the line, its holes lit while it sounds
    if (pipe > 0) {
        cv.fill(kPost, kLineY - kPipeR, pipe, 2 * kPipeR, kPipe);
        cv.fill(kPost, kLineY - kPipeR, pipe, 3 * kPx, kPipeLit);
        cv.fill(kPost, kLineY + kPipeR - 3 * kPx, pipe, 3 * kPx, kPipeDark);
        cv.fill(free0 - 4 * kPx, kLineY - kPipeR - 2 * kPx, 4 * kPx, 2 * kPipeR + 4 * kPx, kPipeDark);
        cv.fill(free0 - 4 * kPx, kLineY - kPipeR - 2 * kPx, 4 * kPx, 3 * kPx, kPipeLit);
        const uint32_t glow = mix(hot, kPipeDark, nearest(255.0f * e));
        for (int x = kPost + 48; x < free0 - 36; x += 60) round(cv, x, kLineY, 10.0f, 8.0f, glow);
    }
    // the birds: the second one first, it stands behind
    const float soft = hard * (1.0f - 0.8f * (float)v[st::VEL_HARD] * 0.001f);
    auto sizeOf = [](float h) { return nearest(330.0f - 215.0f * h); };
    const float bx = pickAt - 84.0f - (float)v[st::VEL_HARD] * 0.14f;
    bird(cv, cast, nearest(bx), footing(bx), sizeOf(soft) * 7 / 8, -1, mix(lane, kSky, 120), mix(lit, kSky, 130), act.n % 5 > 2 ? 0 : Canvas::kMirror);
    // the first: every other time off to the aerial, where it stays a while; else a few steps along the line and back
    constexpr uint32_t kThere = 800, kLeaves = 1500, kBack = 2300;
    int x = nearest(pickAt), y = footing(pickAt) - nearest(12.0f * fabsf(turn.spring())), pose = turn.live() ? (int)(in.turnMs / 90u) & 1 : -1, flip = 0;
    if (act.n & 1 && act.ms < kBack) {
        const bool goes = act.ms < kThere, sits = !goes && act.ms < kLeaves;
        const float part = goes ? (float)act.ms / (float)kThere : sits ? 1.0f : (float)(kBack - act.ms) / (float)(kBack - kLeaves), u = part * part * (3.0f - 2.0f * part);
        const float over = (float)kAerialX - pickAt;
        x = nearest(pickAt + over * u);
        y = nearest((float)y + (float)(aerial - 6 - y) * u - 30.0f * sinf(kPi * u));
        pose = sits ? -1 : (int)(act.ms / 100u) & 1;
        flip = (sits ? act.ms > (kThere + kLeaves) / 2 : goes == (over > 0.0f)) ? Canvas::kMirror : 0;
    } else if (act.ms < kThere) {
        const float part = (float)act.ms / (float)kThere;
        const int step = nearest(27.0f * sinf(kPi * part));
        x -= step;
        y = footing((float)x) - nearest(9.0f * fabsf(sinf(4.0f * kPi * part)));
        flip = part > 0.5f ? Canvas::kMirror : 0;
    }
    bird(cv, cast, x, y, sizeOf(hard), pose, lane, mix(kLit, lit, nearest(255.0f * e)), flip);
    // the feathers, each rocking its way down from the line and gone before the wall
    if (v[st::NOISE] > 0) {
        const float reach = 48.0f + 150.0f * root4((float)v[st::BURST] * 0.002f), wind = (float)v[st::BURST] * 0.004f;
        for (int k = 0; k < kFeathers; ++k) {
            const int size = (v[st::NOISE] / 7 + k) / kFeathers;   // each click grows one of them
            if (size == 0) continue;
            const float way = (float)(ms % 6000u) / 6000.0f + (float)(k * 5 % kFeathers) / (float)kFeathers, down = way - floorf(way);
            const int fx = nearest(pickAt + (float)(k * 37 % 140 - 70) + 21.0f * sinf(wind + 12.0f * down + (float)k)), fy = kLineY + 2 * kPx + nearest(reach * down);
            const int alpha = nearest(255.0f * sinf(kPi * down)), span = 4 * size + 6, wide = 2 * kPx + size / 2;   // its vane, and the quill it hangs from
            cv.fill(fx - span / 2, fy, span, wide, k & 1 ? lit : lane, alpha, wide / 2);
            cv.fill(fx - span / 2 - 2 * kPx, fy + wide - kPx, span / 2 + 2 * kPx, kPx, kLit, alpha);
        }
    }
}

}  // namespace scenes
}  // namespace gfx
