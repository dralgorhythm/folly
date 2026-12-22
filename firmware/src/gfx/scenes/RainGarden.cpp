// DRUM's scene: a rain garden. Each layer is a stone basin with a drop hanging over it, and a hit is the drop landing.
//   SRC     what the water does: round rings (sine), pointed ones (triangle), or thrown drops, large to fine (the three noises)
//   TUNE    how far apart the rings are: low is wide
//   BEND    where the drop hangs: high above the water falls in pitch, a bubble under it rises. The rings near the middle are closer (or wider)
//   TIME    where the leaf floats: there the bend is over
//   SHAPE   rings that thin as they go (exponential), stay even to the last (linear), or three small landings first (multi-peak)
//   ATTACK  how far out the rings begin
//   DECAY   how far they travel
//   LEVEL   how big the drop is, and how strong its rings
// From the middle of the water to its edge is time, the same for ATTACK, TIME and DECAY: a millisecond is close in, four seconds the rim.
// The rings a hit will make are always there, faint, so a knob shows without a note; the hit's front runs out over them and lights each in turn.
#include <math.h>

#include "engines/Drum.h"
#include "gfx/ArtPixel.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Scene.h"

namespace gfx {
namespace scenes {
namespace {

namespace dr = engines::drum;
using art::kPx;
using art::snap;

// Where tools/art/rain_garden.py paints the basins and their spouts, in page pixels.
constexpr int kPoolX[] = {255, 705}, kPoolY = 336, kRx = 180, kSquash = 42;   // a ring's height in 1/100 of its width
constexpr int kSpoutY = 129;                      // the spout's lip: the highest a drop hangs
constexpr int kDeep = 54;                         // how far down the deepest bubble is
constexpr int kNear = 24;                         // how far over the water a drop with no bend hangs
constexpr uint32_t kWater = 0x1a3640, kLit = 0xf4fbf2, kDropDark = 0x0f2229, kLeaf = 0xc86038, kLeafDark = 0x8a3a24;
constexpr int kMostRings = 14;
constexpr float kWide = 45.0f, kTight = 15.0f, kClosest = 9.0f;   // px between rings: at the bottom of TUNE, at its top, and with a BEND over that
constexpr int kSweepLo = 280, kSweepHi = 2400;    // ms a hit takes to cross the basin: DECAY's own time between these
constexpr int kGlowMs = 260;                      // how long a ring stays lit once the front has passed
constexpr int kGone = 160, kGather = 200;         // ms the landing throws water up, then ms the next drop takes to gather
constexpr int kFall = 60;                         // ms the drop's fall stays in the air
constexpr int kSkips = dr::kClapBursts, kSkipMs = 50;   // multi-peak's landings, slowed down enough to see
constexpr int kFlecks = 11, kEdgeDots = 28;       // thrown drops a ring; the dots that mark how far the rings go

struct Layer { int src, tune, bend, time, shape, attack, decay, level; };
Layer layerOf(const int16_t* v, int at) {
    return {v[at + dr::A_SRC], v[at + dr::A_TUNE], v[at + dr::A_BEND], v[at + dr::A_TIME], v[at + dr::A_SHAPE], v[at + dr::A_ATTACK], v[at + dr::A_DECAY], v[at + dr::A_LEVEL]};
}

// Time as a distance from the middle of the water, px, and back.
// By ratio, as the time knobs travel (app/KnobTravel.h), so every click moves it by about a pixel.
constexpr float kRimMs = 4000.0f, kEvenMs = 20.0f, kFirst = 12.0f;   // (under kEvenMs a millisecond is nearly a step of its own; the shortest time is kFirst px off the middle)
float outAt(float ms) { return ms <= 0.0f ? 0.0f : kFirst + ((float)kRx - kFirst) * log1pf(ms / kEvenMs) / log1pf(kRimMs / kEvenMs); }
float msAt(float out) { return out <= kFirst ? 0.0f : kEvenMs * expm1f((out - kFirst) / ((float)kRx - kFirst) * log1pf(kRimMs / kEvenMs)); }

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

// The maple leaf that floats where the bend is over.
void leaf(Canvas& cv, int x, int y) {
    cv.fill(x - 3 * kPx, y, 6 * kPx, kPx, kLeaf);
    cv.fill(x - 2 * kPx, y - kPx, 3 * kPx, kPx, kLeaf);
    cv.fill(x - kPx, y - 2 * kPx, kPx, kPx, kLeaf);
    cv.fill(x - kPx, y + kPx, 3 * kPx, kPx, kLeafDark);
    cv.fill(x + 3 * kPx, y + kPx, 2 * kPx, kPx, kLeafDark);
}

// A drop hanging, `r` px round, drawn out to a point above, with the sky in it; under the water, a bubble.
void drop(Canvas& cv, int cx, int y, float r, uint32_t c, bool under) {
    constexpr int kHalf = 36;
    int16_t top[2 * kHalf] = {}, bot[2 * kHalf] = {}, rimTop[2 * kHalf] = {}, rimBot[2 * kHalf] = {};
    const uint8_t pick[2 * kHalf] = {};
    auto side = [&](int16_t* lo, int16_t* hi, float rr, bool point) {
        for (int i = 0; i < kHalf; ++i) {
            const float x = (float)(i / kPx * kPx + kPx / 2);
            const float round = x < rr ? sqrtf(rr * rr - x * x) : 0.0f, tail = point ? 1.9f * rr * (1.0f - x / (0.7f * rr)) : 0.0f;
            const int up = (int)(round > tail ? round : tail), down = (int)round;
            lo[kHalf + i] = lo[kHalf - 1 - i] = (int16_t)(y - up);
            hi[kHalf + i] = hi[kHalf - 1 - i] = (int16_t)(y + down);
        }
    };
    side(rimTop, rimBot, r + (float)kPx, !under);
    side(top, bot, r, !under);
    const uint32_t rim = under ? c : kDropDark, body = under ? kWater : c;
    cv.columns(cx - kHalf, rimTop, rimBot, pick, 2 * kHalf, rim, rim);
    cv.columns(cx - kHalf, top, bot, pick, 2 * kHalf, body, body);
    const int glint = r > 9.0f ? 2 * kPx : kPx;
    cv.fill(cx - snap((int)(r * 0.5f)), y - snap((int)(r * 0.4f)), glint, glint, kLit);
}

void pool(Canvas& cv, int cx, const Layer& l, const HitFaceIn& in, uint32_t lane) {
    if (l.level <= 0) return;   // still water
    const bool noise = l.src >= dr::kNoiseLp, pointed = l.src == dr::kTri;
    // how far the rings go, and the times the picture runs on
    const float reach = outAt((float)l.decay), begin = outAt((float)l.attack * 0.1f);
    const int own = l.attack / 10 + l.decay, sweep = own < kSweepLo ? kSweepLo : own > kSweepHi ? kSweepHi : own;
    const int grain = l.src == dr::kNoiseLp ? 4 * kPx : l.src == dr::kNoiseBp ? 3 * kPx : 2 * kPx;
    const int skip = l.shape == dr::kMulti ? kSkips * kSkipMs : 0;
    const int age = in.playing && in.ageMs < 60000u ? (int)in.ageMs : -1;
    const int since = age - skip;   // since the landing that throws the rings
    const float at = age < 0 || since < 0 ? -1.0f : since >= sweep ? 2.0f : 1.0f - (1.0f - (float)since / (float)sweep) * (1.0f - (float)since / (float)sweep);   // fast, then slowing
    const float front = at < 0.0f ? -1.0f : at * reach;
    const uint32_t hot = mix(lane, kLit, 225), faint = mix(lane, kWater, 50 + l.level * 100 / 1000);
    flecks(cv, cx, kPoolY, reach, 0, kEdgeDots, false, kPx, faint);   // how far it goes
    if (l.attack > 0) flecks(cv, cx, kPoolY, begin, 0, kEdgeDots / 2, false, kPx, hot, sqrtf((float)l.attack) * 0.15f);   // (they turn as they go out: a tenth of a millisecond is less than a pixel)
    // the rings
    float r = 0.0f;
    for (int k = 0; k < kMostRings; ++k) {
        const float pitch = (float)l.tune + (float)l.bend * expf(-msAt(r) / (float)l.time);
        const float gap = kWide - (kWide - kTight) * pitch / 1350.0f;
        r += gap < kClosest ? kClosest : gap;
        if (k == 0 && r > reach) r = reach;   // the shortest hit still makes one ring
        if (r > reach) break;
        if (r < begin) continue;
        const float thin = l.shape == dr::kLinear ? 1.0f : 1.0f - 0.75f * r / reach;   // how strong the ring is out here
        int glow = 0;
        if (front >= r) {   // passed: how long ago, from the front's own curve
            const float u = 1.0f - sqrtf(1.0f - r / reach);
            const int gone = since - (int)(u * (float)sweep);
            glow = gone < kGlowMs ? 3 - gone * 3 / kGlowMs : 0;   // count-ok: three steps down, so a fading ring is redrawn three times and no more
        }
        const uint32_t c = glow ? mix(hot, faint, (int)((float)(glow * 85) * (0.4f + 0.6f * thin))) : mix(faint, kWater, (int)(255.0f * (0.35f + 0.65f * thin)));
        if (noise) flecks(cv, cx, kPoolY, r, k, kFlecks, true, grain, c);
        else ring(cv, cx, kPoolY, r, pointed, glow == 3 && l.level > 400 ? 2 * kPx : kPx, c);
    }
    if (front > 9.0f && front < reach && front >= begin) {
        if (noise) flecks(cv, cx, kPoolY, front, kMostRings, 2 * kFlecks, true, grain, hot);
        else ring(cv, cx, kPoolY, front, pointed, l.level > 400 ? 2 * kPx : kPx, hot);
    }
    // multi-peak: three small landings on the way to the middle
    for (int k = 0; k < kSkips && skip; ++k) {
        const bool now = age >= k * kSkipMs && age < k * kSkipMs + kGlowMs;
        const int sx = cx - snap((kSkips - k) * 42);
        ring(cv, sx, kPoolY, 12.0f + (now ? (float)(age - k * kSkipMs) / 24.0f : 0.0f), false, kPx, now ? hot : mix(lane, kWater, 120));
    }
    // the leaf, then the drop: gone while its landing throws water up, then gathering again
    const float drift = outAt((float)l.time), turn = 3.0f * (float)l.time / 2000.0f;   // half round the water as it goes out: the long times are close together, and need the room
    leaf(cv, cx + (int)(drift * cosf(turn) + 0.5f), kPoolY + (int)(drift * (float)kSquash * 0.01f * sinf(turn) + 0.5f));
    float size = 6.0f + 16.0f * (float)l.level * 0.001f;
    const bool under = l.bend < 0;
    const int hangs = under ? kPoolY + 8 - l.bend * kDeep / 480 : kPoolY - kNear - (int)size - l.bend * (kPoolY - kNear - kSpoutY - 60) / 480;
    if (since >= 0 && since < kFall) cv.fill(cx - kPx / 2, under ? kPoolY : hangs, kPx, under ? hangs - kPoolY : kPoolY - hangs, hot);
    if (since >= 0 && since < kGone) {
        const int up = since * (kGone - since) * 45 / (kGone * kGone / 4);   // up and back
        for (int s = -2; s <= 2; ++s) cv.fill(cx + s * (9 + since / 6), kPoolY - up * (4 - (s < 0 ? -s : s)) / 4 - kPx, 2 * kPx, 2 * kPx, s ? hot : kLit);   // count-ok: five drops thrown up
        return;
    }
    if (since >= 0 && since < kGone + kGather) size = 6.0f + (size - 6.0f) * (float)(since - kGone) / (float)kGather;
    drop(cv, cx, hangs, under ? size * 0.6f : size, mix(mix(lane, kLit, 215), kWater, 175 + l.level * 80 / 1000), under);
}

}  // namespace

void rainGarden(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    pool(cv, kPoolX[0], layerOf(in.v, 0), in, lane);
    pool(cv, kPoolX[1], layerOf(in.v, dr::kLayerStride), in, lane);
}

}  // namespace scenes
}  // namespace gfx
