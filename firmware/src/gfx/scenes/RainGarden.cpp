// DRUM's scene: a garden in the rain. Each layer is a pond with a great leaf hanging over it, the rain gathers at the leaf's tip, and a hit is the
// drop letting go. A frog on its lily pad keeps well to the side of it.
//   SRC     what the water does: round rings (sine), pointed ones (triangle), or thrown drops, large to fine (the three noises)
//   TUNE    how far apart the rings are: low is wide
//   BEND    how high the leaf hangs: from high above, the water falls in pitch; a bubble under it rises. The rings near the middle are closer (or wider)
//   TIME    where the frog's pad floats, round the outer water
//   SHAPE   rings that thin as they go (exponential), stay even to the last (linear), or three small landings first (multi-peak)
//   ATTACK  how far out the rings begin
//   DECAY   how far they travel
//   LEVEL   how big the drop is, and how strong its rings
// From the middle of the water to its edge is time, the same for ATTACK and DECAY: a millisecond is close in, four seconds the rim.
// The rings a hit will make are always there, faint, so a knob shows without a note; every hit sends one bright ring out over them. The frogs leap,
// call or blink now and then, turn about, and Milo watches whichever did.
#include <math.h>

#include "engines/Drum.h"
#include "gfx/ArtPixel.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace dr = engines::drum;
using art::snap;

// Where tools/art/rain_garden.py paints the basins and their spouts, in page pixels.
constexpr int kPoolX[] = {255, 705}, kPoolY = 336, kRx = 180, kSquash = 42;   // a ring's height in 1/100 of its width
constexpr int kDeep = 54;                         // how far down the deepest bubble is
constexpr int kTip = 255, kHigh = 80;             // where the leaf's tip hangs with no bend, and how much higher with all of it
constexpr uint32_t kWater = 0x1a3640, kLit = 0xf4fbf2;
constexpr Figure kDrop = {4, 2, 21, 32}, kBubble = {30, 14, 21, 21}, kCrown = {58, 4, 32, 32}, kFallen = {98, 6, 34, 30}, kPad = {4, 59, 36, 15}, kFrog = {45, 48, 27, 20}, kLeap = {79, 46, 28, 26}, kCalls = {111, 48, 27, 21}, kBlinks = {143, 48, 27, 20}, kLeaf = {180, 2, 64, 39}, kMilo[] = {{181, 61, 22, 29}, {213, 61, 22, 29}};
constexpr int kMostRings = 14;
constexpr float kWide = 45.0f, kTight = 15.0f, kClosest = 9.0f;   // px between rings: at the bottom of TUNE, at its top, and with a BEND over that
constexpr int kSweepLo = 700, kSweepHi = 2600;    // ms a ring takes to cross the water: DECAY's own time between these
constexpr int kFall = 90, kGone = 230, kGather = 700;   // ms the drop falls, then the landing throws water up, then the next one gathers
constexpr int kSkips = dr::kClapBursts, kSkipMs = 50;   // multi-peak's landings, slowed down enough to see
constexpr int kFlecks = 11, kEdgeDots = 28, kFronts = 3;   // thrown drops a ring; the dots that mark how far the rings go; hits still on their way out

struct Layer { int src, tune, bend, time, shape, attack, decay, level; };
Layer layerOf(const int16_t* v, int at) {
    return {v[at + dr::A_SRC], v[at + dr::A_TUNE], v[at + dr::A_BEND], v[at + dr::A_TIME], v[at + dr::A_SHAPE], v[at + dr::A_ATTACK], v[at + dr::A_DECAY], v[at + dr::A_LEVEL]};
}

// Time as a distance from the middle of the water, px, and back.
// By ratio, as the time knobs travel (app/KnobTravel.h), so every click moves it by about a pixel.
constexpr float kRimMs = 4000.0f, kEvenMs = 20.0f, kFirst = 12.0f;   // (under kEvenMs a millisecond is nearly a step of its own; the shortest time is kFirst px off the middle)
float outAt(float ms) { return ms <= 0.0f ? 0.0f : kFirst + ((float)kRx - kFirst) * logf(1.0f + ms / kEvenMs) / logf(1.0f + kRimMs / kEvenMs); }
float msAt(float out) { return out <= kFirst ? 0.0f : kEvenMs * (expf((out - kFirst) / ((float)kRx - kFirst) * logf(1.0f + kRimMs / kEvenMs)) - 1.0f); }

float heightAt(float x, float rx, bool pointed) {   // half a ring's height, x px from its middle
    const float ry = rx * (float)kSquash * 0.01f;
    return x >= rx ? 0.0f : pointed ? ry * (rx - x) / rx : ry * sqrtf(1.0f - x * x / (rx * rx));
}

// One ring: its far half, its near half, and the two ends that join them. An art pixel wide, but placed to the screen pixel: a slow ring glides,
// and a knob's every click moves it.
void ring(Canvas& cv, int cx, int cy, float out, bool pointed, int thick, uint32_t c) {
    const int rx = (int)(out + 0.5f);
    if (rx < 2 * kPx || rx > kRx) return;
    static_assert(2 * kRx <= kWidth);
    int16_t *const up = gColumns.a, *const down = gColumns.b;
    int h = 0;
    for (int i = 0; i < rx; ++i) {
        h = (int)(heightAt((float)(i / kPx * kPx + kPx / 2), out, pointed) + 0.5f);
        up[rx + i] = up[rx - 1 - i] = (int16_t)(cy - h);
        down[rx + i] = down[rx - 1 - i] = (int16_t)(cy + h);
    }
    cv.curve(cx - rx, up, 2 * rx, thick, c);
    cv.curve(cx - rx, down, 2 * rx, thick, c);
    for (int side = -1; side <= 1; side += 2) cv.fill(side < 0 ? cx - rx : cx + rx - thick, cy - h, thick, 2 * h + 1, c);
}

// The same distance out as `n` marks, `size` px each, the first `turn` marks round; `rough`: water thrown there, no two alike.
void flecks(Canvas& cv, int cx, int cy, float out, int which, int n, bool rough, int size, uint32_t c, float turn = 0.3f) {
    for (int k = 0; k < n; ++k) {
        uint32_t r = (uint32_t)(which * n + k + 1) * 2654435761u;   // its place: the same every time it is drawn
        r ^= r >> 15;
        const float a = 6.2832f * ((float)k + (rough ? (float)(r % 100u) * 0.008f : turn)) / (float)n;
        const float d = rough ? out - (float)((r >> 9) % 9u) : out;
        cv.fill((int)((float)cx + d * cosf(a) + 0.5f) - size / 2, (int)((float)cy + d * (float)kSquash * 0.01f * sinf(a) + 0.5f) - size / 2, size, size > kPx ? size - kPx : kPx, c);
    }
}

// The lily pad with its middle at (x, y), and the frog on it: it does one thing at a time, to the end, and never the same twice running.
void frog(Canvas& cv, const Backdrop& cast, int x, int y, const Moves& m, uint32_t which, float spring, int flip) {
    constexpr int kSize = 176;
    auto put = [&](const Figure& f, int foot) { cv.figure(x - (f.w * kSize >> 8) * kPx / 2, foot - (f.h * kSize >> 8) * kPx, f.w, f.h, cast, f.x, f.y, 0, 0, flip, 255, 0, 0, kSize); };
    const uint32_t does = (m.slow.n + which) % 4u, at = m.slow.ms;   // count-ok: leaps, calls, sits, calls
    const int up = nearest((does == 0 ? 33.0f * sinf(kPi * (at < 440u ? (float)at / 440.0f : 1.0f)) : 0.0f) + 14.0f * fabsf(spring));
    const bool calls = does & 1u && bout(at, 200, 700) + bout(at, 800, 1300) > 0.3f, blinks = (m.runMs + which * 1900u) % 4700u < 160u;
    put(kPad, y + 15 + (up > 0 && up < 9 ? kPx : 0));
    put(up > 4 ? kLeap : calls ? kCalls : blinks ? kBlinks : kFrog, y + 3 - up);
}

void pool(Canvas& cv, const Backdrop& cast, int cx, const Layer& l, const HitFaceIn& in, uint32_t lane) {
    if (l.level <= 0) return;   // still water
    const bool noise = l.src >= dr::kNoiseLp, pointed = l.src == dr::kTri;
    // how far the rings go, and the times the picture runs on
    const float reach = outAt((float)l.decay), begin = outAt((float)l.attack * 0.1f);
    const int own = l.attack / 10 + l.decay, sweep = own < kSweepLo ? kSweepLo : own > kSweepHi ? kSweepHi : own;
    const int grain = l.src == dr::kNoiseLp ? 6 * kPx : l.src == dr::kNoiseBp ? 4 * kPx : 3 * kPx;
    const int skip = l.shape == dr::kMulti ? kSkips * kSkipMs : 0;
    const int age = (int)in.moves.past[0], falls = age - skip, since = falls - kFall;   // since the drop let go, and since it landed
    const uint32_t hot = mix(lane, kLit, 225), faint = mix(lane, kWater, 70 + l.level * 130 / 1000);
    const Turn turn{in.turnMs, in.turnWay};
    flecks(cv, cx, kPoolY, reach, 0, kEdgeDots, false, kPx, faint, 0.3f + (float)l.level * 0.012f);   // how far it goes
    if (l.attack > 0) ring(cv, cx, kPoolY, begin, false, 3 * kPx, mix(lane, kLit, 150));   // the edge of the water ATTACK keeps still
    if (l.attack > 0) flecks(cv, cx, kPoolY, begin, 0, kEdgeDots / 2, false, 2 * kPx, hot, sqrtf((float)l.attack) * 0.4f);   // (they turn as they go out: a tenth of a millisecond is less than a pixel)
    // the rings
    float r = 0.0f;
    for (int k = 0; k < kMostRings; ++k) {
        const float pitch = (float)l.tune + (float)l.bend * expf(-msAt(r) / (float)l.time);
        const float free = kWide - (kWide - kTight) * pitch / 1350.0f, gap = free < kClosest ? kClosest : free;
        r += gap * (1.0f + 0.16f * turn.spring());   // a knob's turn sets the water swaying
        const int thick = gap > 30.0f ? 4 * kPx : gap > 20.0f ? 3 * kPx : 2 * kPx;
        if (k == 0 && r > reach) r = reach;   // the shortest hit still makes one ring
        if (r > reach) break;
        if (r < begin) continue;
        const float thin = l.shape == dr::kLinear ? 1.0f : 1.0f - 0.75f * r / reach;   // how strong the ring is out here
        const uint32_t c = mix(faint, kWater, (int)(255.0f * (0.35f + 0.65f * thin)));
        if (noise) flecks(cv, cx, kPoolY, r, k, kFlecks, true, grain, c);
        else ring(cv, cx, kPoolY, r, pointed, thick - kPx, c);
    }
    for (int h = kFronts - 1; h >= 0; --h) {   // a bright one for every hit, quick at first, and fainter as it widens
        const float part = ((float)in.moves.past[h] - (float)(skip + kFall)) / (float)sweep;
        if (part <= 0.0f || part >= 1.0f) continue;
        const float out = begin + (reach - begin) * (1.0f - (1.0f - part) * (1.0f - part));
        const uint32_t c = mix(hot, faint, nearest(255.0f * (1.0f - part)));
        if (out < 9.0f) continue;
        if (noise) flecks(cv, cx, kPoolY, out, kMostRings, 2 * kFlecks, true, grain, c);
        else ring(cv, cx, kPoolY, out, pointed, l.level > 400 ? 3 * kPx : 2 * kPx, c);
    }
    // multi-peak: three small landings on the way to the middle
    for (int k = 0; k < kSkips && skip; ++k) {
        const float now = ringing(in.moves, 40.0f, 160.0f, (float)(k * kSkipMs));
        const int sx = cx - snap((kSkips - k) * 42);
        ring(cv, sx, kPoolY, 12.0f + 9.0f * now, false, kPx, mix(hot, mix(lane, kWater, 120), nearest(255.0f * now)));
    }
    // the frog, round the outer water on the side away from the other pond, then the drop on its leaf
    const bool second = cx > kPoolX[0];
    const float drift = outAt((float)l.time) / (float)kRx, way = (second ? 0.0f : kPi) + (second ? 1.0f : -1.0f) * (2.2f * drift - 1.0f);
    frog(cv, cast, cx + nearest((float)kRx * (0.68f + 0.16f * drift) * cosf(way)), kPoolY + nearest((float)(kRx * kSquash) * 0.0075f * sinf(way)), in.moves, second, turn.spring(), second ? Canvas::kMirror : 0);
    const float full = (0.26f + 0.36f * (float)l.level * 0.001f) * (1.0f + 0.15f * turn.spring());   // of the painted drop
    const bool under = l.bend < 0;
    const uint32_t c = mix(lane, kLit, 200 + l.level * 55 / 1000), lit = mix(lane, kLit, 60);
    const int tip = kTip - (under ? kHigh / 2 : l.bend * kHigh / 480) - nearest(9.0f * shaken(in.moves, 900.0f, 0.012f) + 9.0f * turn.spring());   // the leaf springs up as it lets go
    const int leafX = second ? cx - 2 : cx - (kLeaf.w - 1) * kPx + 2, stalk = second ? leafX + kLeaf.w * kPx : leafX, foot = tip - (kLeaf.h - 13) * kPx;
    for (int k = 0; k < 8; ++k) cv.fill(stalk + (second ? 1 : -1) * k * 5 - 3, foot - (k + 1) * (foot - 66) / 8, 2 * kPx, (foot - 66) / 8 + 1, 0x2f6b3c);   // count-ok: its stalk, up into the crowns
    cv.figure(leafX, tip - (kLeaf.h - 1) * kPx, kLeaf.w, kLeaf.h, cast, kLeaf.x, kLeaf.y, lane, lit, second ? Canvas::kMirror : 0);
    if (since >= 0 && since < kGone) {
        const Figure& f = since < kGone * 2 / 3 ? kCrown : kFallen;
        const int s = nearest(256.0f * (0.35f + 0.9f * full) * (0.3f + 0.75f * sinf(0.5f * kPi * (float)since / (float)kGone)));   // it grows as it goes up
        cv.figure(cx - (f.w * s >> 8) * kPx / 2, kPoolY + 9 - (f.h * s >> 8) * kPx, f.w, f.h, cast, f.x, f.y, hot, kLit, 0, 255, 0, 0, s);
    }
    const float grown = since < kGone ? 0.0f : since < kGone + kGather ? (float)(since - kGone) / (float)kGather : 1.0f;
    const int s = nearest(256.0f * full * (falls < 0 ? 1.0f : falls < kFall ? 0.8f : 0.15f + 0.85f * grown));
    if (under) {   // it comes up instead, and is gone where the drop would land
        const int deep = kPoolY + 8 - l.bend * kDeep / 480, y = falls >= 0 && falls < kFall ? deep + (kPoolY - deep) * falls / kFall : deep;
        cv.figure(cx - (kBubble.w * s >> 8) * kPx / 2, y - (kBubble.h * s >> 8) * kPx / 2, kBubble.w, kBubble.h, cast, kBubble.x, kBubble.y, c, lit, 0, 255, 0, 0, s);
        return;
    }
    const int high = (kDrop.h * s >> 8) * kPx, y = falls >= 0 && falls < kFall ? tip + (kPoolY - high - tip) * falls * falls / (kFall * kFall) : tip;
    if (y > tip) cv.fill(cx - kPx / 2, tip + (y - tip) / 3, kPx, y - tip - (y - tip) / 3, hot, 150);   // the way it came, so the eye can follow
    cv.figure(cx - (kDrop.w * s >> 8) * kPx / 2, y - (y > tip ? 0 : kPx), kDrop.w, kDrop.h, cast, kDrop.x, kDrop.y, c, lit, 0, 255, 0, 0, s);
}

}  // namespace

void rainGarden(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    pool(cv, *in.cast, kPoolX[0], layerOf(in.v, 0), in, lane);
    pool(cv, *in.cast, kPoolX[1], layerOf(in.v, dr::kLayerStride), in, lane);
    const Figure& milo = kMilo[swaying(in.moves.runMs, 4300) > 0.5f];
    cv.figure(480 - milo.w * kPx / 2, 429 - milo.h * kPx, milo.w, milo.h, *in.cast, milo.x, milo.y, lane, lane, in.moves.slow.n % 4u >= 2u ? 0 : Canvas::kMirror);   // count-ok: the frogs' four turns
}

}  // namespace scenes
}  // namespace gfx
