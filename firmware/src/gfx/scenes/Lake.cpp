#include "gfx/scenes/Lake.h"

#include <string.h>

#include <initializer_list>

namespace gfx {
namespace lake {
namespace {

using scenes::nearest;
constexpr int kGapless = kBar / kPx;   // the art columns of a bar and its gap
constexpr uint32_t kFlame = 0xe86834, kHot = 0xfaaa4a, kWhiteHot = 0xfff0c4, kLog = 0x5c3a2c, kUnlit = 0x967870, kWire = 0x3a2e46;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float eased(float u) { return u * u * (3.0f - 2.0f * u); }

// The bars `share` of their height, in gColumns. A height of nothing is a line on the water, in the second colour
void bars(Canvas& cv, const uint8_t* up, const uint8_t* down, const Ink& ink, float share, uint32_t c, uint32_t rest) {
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    const int n = kWidth / kPx - ink.from * kGapless;
    for (int i = 0; i < n; ++i) {
        const int bar = ink.from + i / kGapless, h = nearest(share * (float)up[bar]), d = nearest(share * (float)down[bar]);
        const bool gap = i % kGapless == kGapless - 1 && (bar + 1) % ink.joined == 0, flat = h + d < 2;
        gColumns.pick[i] = flat;
        lo[i] = (int16_t)(gap || (flat && !rest) ? kMid : kMid - h);
        hi[i] = (int16_t)(gap || (flat && !rest) ? kMid : kMid + kPx + d);
    }
    cv.columns(ink.from * kBar, lo, hi, gColumns.pick, n, c, rest, kPx);
}

uint32_t gBarNo;   // the bar of time the newest one stands for

}  // namespace

float seen(float level) { return level <= 0.0f ? 0.0f : unit(1.5f * sqrtf(level * sqrtf(level))); }
int lightY(float up, int y) { return y - nearest(up * (float)kLampReach); }

Water::Water(uint32_t key, uint32_t nowMs, bool runs) {
    constexpr uint32_t kBarsIn50Ms = 3;   // the display's 60 a second: two bars to a picture at 30
    const uint32_t no = (uint32_t)((uint64_t)nowMs * kBarsIn50Ms / 50);
    if (gWaves.key != key) {
        opened_ = true;
        gWaves.key = key;
        memset(&gWaves.a, 0, 3 * sizeof(Wave));   // count-ok: a, b and c
    } else if (runs) {
        came_ = no - gBarNo < (uint32_t)kBars ? (int)(no - gBarNo) : kBars;
    }
    gBarNo = no;
}
int8_t* Water::row(int i) const { return (i == 0 ? gWaves.a : i == 1 ? gWaves.b : gWaves.c).y; }
int8_t* Water::stream(int i) const {   // four of them after each row
    constexpr int kEach = kStreams / 3;
    static_assert(kBars + kEach * kStreamBars <= kWaveCols, "a row and its streams fit a wave");
    return row(i / kEach) + kBars + i % kEach * kStreamBars;
}
void Water::bring(int8_t* bars, int n, float height) const {
    const int in = came_ < n ? came_ : n, was = bars[0], to = nearest(127.0f * unit(height)), over = to > was && in > 2 ? 2 : in;   // up at once, down in a slope
    memmove(bars + in, bars, (size_t)(n - in));
    for (int i = 0; i < in; ++i) bars[i] = (int8_t)(i < over ? to + (was - to) * i / over : was);
}

void wave(Canvas& cv, const uint8_t* up, const uint8_t* down, const Ink& ink) {
    bars(cv, up, down, ink, 1.0f, ink.c, mix(ink.c, kWater, 150));
    if (ink.pale > 0.0f) bars(cv, up, down, ink, ink.pale, mix(ink.c, kPale, 115), 0);
}

void ropes(Canvas& cv, float top, float press, int x0) {
    const int at = nearest(top);
    const uint32_t c = mix(kPale, 0xd8b890, nearest(255.0f * unit(press)));
    for (const int y : {kMid - at - kPx, kMid + kPx + at}) {
        cv.fill(x0, y, kWidth - x0, kPx, c);
        if (press > 0.0f) cv.fill(x0, y - kPx, kWidth - x0, 3 * kPx, kLamp, nearest(70.0f * unit(press)));
    }
}

void lights(Canvas& cv, const Knot* knots, int n, bool lit, const scenes::Turn& turn, int y) {
    constexpr int kApart = 27, kBulb = 2 * kPx;
    int16_t* const ys = gColumns.a;
    const float swing = 7.0f * turn.spring();
    int k = 0;
    for (int x = 0; x < kWidth; ++x) {
        while (k < n && x >= knots[k].x) ++k;
        const Knot a = knots[k ? k - 1 : 0], b = knots[k < n ? k : n - 1];
        const float u = b.x > a.x ? (float)(x - a.x) / (float)(b.x - a.x) : 0.0f;
        ys[x] = (int16_t)(y - nearest((a.up + (b.up - a.up) * eased(u)) * (float)kLampReach - (3.0f + swing) * 4.0f * u * (1.0f - u)));
    }
    cv.curve(0, ys, kWidth, kPx, kWire);
    for (int x = kApart / 2; x < kWidth; x += kApart) cv.fill(x - kBulb / 2, ys[x] + kPx - 1, kBulb, kBulb, lit ? kLamp : kUnlit);
}

void pole(Canvas& cv, int x, int y) {
    const int top = y - kLampReach - 9 * kPx;
    cv.fill(x - kPx, top, 2 * kPx, kShore - top, kInk);
    cv.fill(x - 4 * kPx, kShore - kPx, 8 * kPx, 2 * kPx, kStone);
    for (const int side : {-1, 1}) cv.fill(x + side * 10 * kPx - 2 * kPx, y, 4 * kPx, kPx, kPale);
}

void lantern(Canvas& cv, int x, float up, int r, const scenes::Turn& turn, int y) {
    const bool on = fabsf(up) > 0.004f;
    const int at = lightY(up, y) + nearest(4.0f * turn.spring()), cap = r / 2;
    if (on) art::disc(cv, x, at, r + 3 * kPx, kLamp, 50, true);
    art::disc(cv, x, at, r, on ? 0xe8944c : 0x6e5a60, 255, true);
    art::disc(cv, x, at, r - kPx, on ? kLamp : kUnlit, 255, true);
    cv.fill(x - cap, at - r - 2 * kPx, 2 * cap, 2 * kPx, kInk);
    cv.fill(x - cap, at + r, 2 * cap, kPx, kInk);
}

void fire(Canvas& cv, int x, int y, float drive, int size, const Moves& m) {
    const float big = (float)(size - 1), flare = scenes::ringing(m, 40.0f, 200.0f) * m.heard;
    const float tall = (3.0f + 2.5f * big + (16.0f + 7.0f * big) * drive) * (1.0f + 0.3f * flare * drive), wide = (2.6f + 1.7f * big + (2.4f + 2.5f * big) * drive) * kPx;
    const int raft = (5 + 7 * size) * kPx / 2 * 2, logs = raft * 2 / 3;
    cv.fill(x - raft / 2, y, raft, size * kPx, kStone);
    cv.fill(x - raft / 2 + kPx, y + size * kPx, raft - 2 * kPx, 2 * kPx, kInk);
    cv.fill(x - logs / 2, y - size * kPx, logs, size * kPx, kLog);
    const int rows = (int)tall + 1, foot = y - size * kPx;
    for (int layer = 0; layer < 2; ++layer)   // the flame, and the white in it
        for (int k = 0; k < (layer ? rows / 2 : rows); ++k) {
            const float left = 1.0f - (float)k / tall, lean = (float)k / tall * (3.0f + 5.0f * drive);
            const float w = (layer ? 0.5f : 1.0f) * (left * wide + 3.0f * sinf(1.1f * (float)k - 0.011f * (float)(m.runMs % 57120u)));
            const int half = nearest(w), at = x + nearest(lean * scenes::swaying(m.runMs, 640, -0.35f * (float)k));
            if (half > 0) cv.fill(at - half, foot - (k + 1) * kPx, 2 * half, kPx, layer ? kWhiteHot : (float)k > 0.55f * tall ? kFlame : kHot);
        }
}

void lighthouse(Canvas& cv, int x, float light) {
    const int lamp = kNear - 11 * kPx + 1;
    if (light > 0.0f)
        for (const int far : {9, 6}) art::disc(cv, x + 1, lamp, nearest((2.0f + (float)far * unit(light)) * kPx), kLamp, nearest(60.0f * unit(light)), true);
    for (int k = 0; k < 3; ++k) cv.fill(x - 2 * kPx, kNear - (9 - 3 * k) * kPx, 5 * kPx, 3 * kPx, k % 2 ? 0xe8dccc : 0xb8503c);   // count-ok: its three stripes
    cv.fill(x - 2 * kPx, kNear - 12 * kPx, 5 * kPx, 3 * kPx, mix(kLamp, kUnlit, nearest(255.0f * unit(light))));
    cv.fill(x - kPx, kNear - 13 * kPx, 3 * kPx, kPx, kInk);
    cv.fill(x - 6 * kPx, kNear - kPx, 13 * kPx, 2 * kPx, kInk);
}

void mountains(Canvas& cv, int x, float mist, uint32_t runMs) {
    constexpr int kTall = 13;
    for (const int side : {-1, 1})
        for (int k = 0; k < kTall; ++k) {
            const int half = (k * 5 + 4) / 8 + 1, y = kNear - (kTall - 1 - k) * kPx;
            cv.fill(x + (side * 10 - half) * kPx, y, 2 * half * kPx, kPx, k < 3 ? 0xf0e2dc : side < 0 ? 0x705c86 : 0x54466e);
        }
    const float up = 10.0f * unit(mist);
    for (int k = 0; (float)k < up; ++k) {
        const int half = (24 - k) * kPx, at = x + nearest(9.0f * scenes::swaying(runMs, 5200, 1.7f * (float)k));
        cv.fill(at - half, kNear - k * kPx, 2 * half, kPx, 0xd6c8d6, nearest(150.0f * unit(up - (float)k)) * (k % 2 ? 2 : 3) / 3);
    }
}

}  // namespace lake
}  // namespace gfx
