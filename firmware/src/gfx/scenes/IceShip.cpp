#include <string.h>

#include "gfx/SheetRoom.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// ICE's place. The sky and the ice are the backdrop, the ship and the seal figures of its cast, and so are the old cracks once more, to be lit; the new
// crack, and the snow we stand on, are drawn.
namespace gfx::scenes {
namespace {

constexpr int kAcross = kWidth / kPx, kIce = 80, kOurs = 150, kBow = 98;   // the first row of the ice, the row where the crack gets to us, and its column
constexpr Figure kShip = {0, 1, 128, 84}, kSmall = {130, 1, 66, 46}, kSeal[] = {{200, 1, 56, 30}, {200, 33, 56, 30}};
constexpr int kOld = 108, kFrom = 82, kRows = 74, kHalf = kAcross / 2;   // the row the old cracks are kept from; the sheet's first row on the page, and its size
enum Ink : uint8_t { TINT = 4, GLOW = 5, OLD = 8, CORE = 11 };   // the brighter over the duller; a glow has 3 steps, an old crack too, a new one 5
constexpr int kKnees = 13, kRuns = 4;                // the bends of the new one; how many hits are on their way at once
constexpr int8_t kLean[kKnees + 1] = {0, 8, -11, 9, -7, 12, -9, 10, -12, 8, -10, 12, -8, 0};
constexpr uint32_t kSnow = 0xe4f0ec, kWhite = 0xfcfffa;

struct State { float far, bend, echo, shore, width, keep, wet; };
State gState;
SheetRoom gSheet((size_t)kHalf * (kRows + 1));
Backdrop gIce;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
int alphaOf(float v) { return 32 * nearest(8.0f * unit(v)) * 255 / 256; }
// Our side's edge at column x, art pixels: low before the ship, where the crack comes in
float edgeAt(int x) { const float d = ((float)x - 146.0f) * (1.0f / 160.0f); return 151.0f - 23.0f * fabsf(d) * (0.45f + 0.55f * fabsf(d)) + 0.9f * sinf((float)x * 0.21f) + 0.6f * sinf((float)x * 0.09f + 1.0f); }

}  // namespace

void iceShip(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Ice& to, const Moves& moves) {
    if (!cast) return;
    State& s = gState;
    const float way = opened ? 1.0f : 1.0f - powf(0.62f, dtMs * 0.03f);
    float* const now = &s.far;
    const float knobs[] = {to.far, to.bend, to.echo, to.shore, to.width, to.keepLow, to.wet};
    for (int i = 0; i < (int)(sizeof knobs / sizeof knobs[0]); ++i) now[i] += (knobs[i] - now[i]) * way;

    const float size = 0.84f * powf(0.286f, s.far), hit = ringing(moves, 20.0f, 100.0f);
    const float hullX = 118.0f - 6.0f * s.far, hullY = (float)kIce + 2.0f + 25.8f * size, y0 = hullY + 3.0f * size, x0 = hullX + 4.0f * size;
    const float crossMs = 90.0f + 400.0f * s.far, backMs = to.shoreMs;   // the lows leave later and go slower

    // The ice is a sheet worked out anew for each picture. The shock under all of it comes first: it leaves the lane's colour in the ice, and every old crack lights as it passes
    uint8_t* const px = gSheet.px();
    memset(px, 0, (size_t)kHalf * (kRows + 1));
    const auto run = [&](int x0_, int x1_, int y, uint8_t c) {   // over what is no brighter than it
        if (y < kFrom || y >= kFrom + kRows) return;
        uint8_t* const row = px + (size_t)(y - kFrom + 1) * kHalf;
        for (int x = x0_ > 0 ? x0_ : 0; x < x1_ && x < kAcross; ++x) {
            uint8_t& b = row[x >> 1];
            const int at = (x & 1) * 4;
            if ((b >> at & 15) < c) b = (uint8_t)((b & (240 >> at)) | c << at);
        }
    };
    constexpr float kFlat = 2.5f, kReach = 74.0f;
    const float ran = (float)moves.past[0] / crossMs, stays = unit(1.9f - ran);
    if (stays > 0.0f) {
        for (int y = kFrom; y < kFrom + kRows; ++y) {
            const float dy = (float)y - hullY, r = kReach * ran;   // (every other row, as the ice smears light)
            if (r <= fabsf(dy) || y & 1) continue;
            const float in = fmaxf(r - 20.0f, 0.0f);   // how thick the wave is
            const int mid = nearest(hullX), h = nearest(kFlat * sqrtf(r * r - dy * dy)), gap = in > fabsf(dy) ? nearest(kFlat * sqrtf(in * in - dy * dy)) : 0;
            run(mid - h, mid - gap, y, TINT);
            run(mid + gap, mid + h, y, TINT);
        }
        const uint8_t clear = (uint8_t)((cast->px[0] & 15) * 17), line = cast->px[0] >> 4;   // count-ok: two to a byte
        for (int y = kOld; y < kFrom + kRows; ++y)
            for (int x = 0; x < kHalf; ++x) {
                const uint8_t b = cast->px[(size_t)y * kHalf + (size_t)x];
                if (b == clear) continue;
                const float dx = ((float)(2 * x) - hullX) / kFlat, dy = (float)y - hullY, behind = kReach * ran - sqrtf(dx * dx + dy * dy);
                const int lit = nearest(3.0f * stays * (behind < 0.0f ? 1.0f + behind * 0.09f : 1.0f - behind * 0.016f));
                if (lit > 0) for (int k = 0; k < 2; ++k) if ((b >> (4 * k) & 15) == line) run(2 * x + k, 2 * x + k + 1, y, (uint8_t)(OLD - 1 + lit));   // count-ok: two to a byte
            }
    }

    // the crack to us, and with ECHO another back to her, which sets off as far along our side as SHORE is late
    const auto crack = [&](float fromX, float there, bool back, float strong, float turned = 1.0f) {
        if (strong < 0.02f) return;
        const float top = back ? y0 + 1.0f : y0;
        int last = -1;
        for (int y = nearest(back ? between((float)kOurs, top, s.echo * (1.75f - 0.75f * s.echo)) : top); y < kOurs; ++y) {   // (how far back it gets is ECHO)
            const float v = sqrtf(((float)y - top) / ((float)kOurs - top)), u = powf(v, 1.333f);   // how far along it is: v by time, u by its bends
            const float at = u * (float)kKnees;
            const int n = at < (float)(kKnees - 1) ? (int)at : kKnees - 1;
            const float lean = between((float)kLean[n], (float)kLean[n + 1], at - (float)n) * (0.08f + 0.42f * s.bend + 1.25f * s.bend * v * v + 0.1f * v);
            const int x = nearest(fromX + (there - fromX) * v * v + turned * lean);
            if (last < 0) last = x;
            const int a = x < last ? x : last, wide = (x < last ? last - x : x - last) + 1 + (v > 0.55f) + (v > 0.85f);
            float tip = 0.0f, low = 0.24f;   // (never quite gone, so what a knob does to it is seen between the hits)
            for (int i = 0; i < kRuns; ++i) {
                const float age = (float)moves.past[i] - (back ? crossMs + backMs : 0.0f), q = back ? 1.0f - v : v;
                const float since = age - q * crossMs, slow = age - (0.55f + 1.15f * q) * crossMs;
                if (since >= 0.0f) tip = fmaxf(tip, expf(-since * (1.0f / 150.0f)));
                if (slow >= 0.0f) low = fmaxf(low, expf(-slow * (1.0f / 320.0f)));
            }
            const int soft = nearest((2.0f + 7.0f * v) * (0.5f + 0.5f * low) * (0.2f + 0.9f * s.wet) * (back ? 0.55f + 1.1f * s.echo : 1.0f));
            run(a - soft, a + wide + soft, y, (uint8_t)(GLOW + nearest(2.0f * low * strong)));
            run(a, a + wide, y, (uint8_t)(CORE + nearest(4.0f * tip * strong)));
            last = x;
        }
    };
    const float landing = 158.0f + 52.0f * s.shore;
    // the left ear's and the right one's: they are one until WIDTH takes them apart
    crack(x0, (float)kBow - 44.0f * s.width, false, s.wet);
    if (s.width > 0.02f) crack(x0, (float)kBow + 36.0f * s.width, false, s.wet, 1.0f - 2.0f * unit(5.0f * s.width));
    crack(x0 + 34.0f * size, landing, true, s.wet * unit(16.0f * s.echo), -1.0f);

    // its colours: with WET they stand off the ice
    px[0] = 0 | 1 << 4;   // the sheet's keys (gfx/Cast.h): nothing here has them
    px[1] = 2 | 3 << 4;
    const auto ink = [&](int i, uint32_t c, float on) { gIce.pal[i] = rgb565(mix(c, 0x3a7484, nearest(255.0f * on * (0.12f + 0.88f * s.wet)))); };
    ink(TINT, lane, 0.42f * stays);
    for (int i = 0; i < 3; ++i) ink(GLOW + i, lane, 0.5f + 0.25f * (float)i), ink(OLD + i, mix(lane, kWhite, 50), 0.5f + 0.25f * (float)i);   // count-ok: three steps
    for (int i = 0; i < 5; ++i) ink(CORE + i, kWhite, 0.6f + 0.1f * (float)i);   // count-ok: five
    gIce.px = px;
    gIce.w = kAcross;
    gIce.h = kRows + 1;
    gIce.art = kPx;
    gIce.live = true;
    ++gIce.hash;   // another picture
    cv.figure(0, kFrom * kPx, kAcross, kRows, gIce, 0, 1, 0, 0);

    // the ship: a hit throws her up a little
    const Figure& f = size > 0.47f ? kShip : kSmall;
    const float painted = size > 0.47f ? 0.88f : 0.47f, k = size / painted;
    const float keelX = size > 0.47f ? 58.0f : 29.0f, keelY = size > 0.47f ? 79.0f : 43.0f;
    cv.figure(nearest((hullX - keelX * k) * kPx), nearest((hullY - keelY * k - 3.0f * hit * size) * kPx), f.w, f.h, *cast, f.x, f.y, lane, mix(0xfff0c0, 0xf0c070, nearest(255.0f * hit)), 0, 255, 0, 0, nearest(256.0f * k));

    // our side: KEEP LOW is how high its ice stands
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    const float up = 3.0f - 15.0f * s.keep;
    static constexpr struct { uint8_t down; uint32_t c; } kLayers[] = {{0, kSnow}, {2, 0x9cc4c8}, {5, 0x8cb8c0}, {20, 0x6ca0ac}, {34, 0x4c8494}, {100, 0}};
    const auto topOf = [&](int layer, int x) { const float d = (float)kLayers[layer].down; return (int16_t)(nearest(edgeAt(x) + up + d * (d > 5.0f ? 1.0f + 0.4f * s.keep : 1.0f)) * kPx); };
    for (int x = 0; x < kAcross; ++x) hi[x] = topOf(0, x), pick[x] = 0;
    for (int i = 0; kLayers[i].c; ++i) {
        for (int x = 0; x < kAcross; ++x) lo[x] = hi[x], hi[x] = topOf(i + 1, x);
        cv.columns(0, lo, hi, pick, kAcross, kLayers[i].c, 0, kPx);
    }
    // what lands runs along its edge to where it sets off again, and throws up a little ice
    const float landed = (float)moves.past[0] - crossMs;
    if (landed > 0.0f && landed < backMs && s.echo > 0.02f) {
        const int x = nearest(between((float)kBow, landing, landed / backMs));
        cv.fill((x - 5) * kPx, nearest(edgeAt(x) + up) * kPx, 10 * kPx, 2 * kPx, mix(lane, kWhite, 150), alphaOf(s.wet * s.echo + 0.2f));
    }
    if (landed > 0.0f && landed < 550.0f)
        for (int i = 0; i < 18; ++i) {   // count-ok: chips
            const float q = (float)(i * 158 % 256) * (1.0f / 256.0f), r = (float)(i * 95 % 256) * (1.0f / 256.0f), t = landed * 0.001f;
            const float y = (float)kOurs + up - (95.0f + 120.0f * r) * t * (0.4f + 0.6f * s.wet) + 330.0f * t * t;
            if (y < (float)kOurs + up + 4.0f) cv.fill(nearest(((float)kBow + (i & 1 ? 36.0f : -44.0f) * s.width + (q - 0.5f) * 190.0f * t) * kPx), nearest(y * kPx), (1 + (i % 3 == 0)) * kPx, (1 + (i % 3 == 0)) * kPx, i % 3 ? kWhite : mix(lane, kWhite, 130), alphaOf(s.wet));
        }
    const Figure& seal = kSeal[ringing(moves, 60.0f, 260.0f) > 0.45f];
    cv.figure(226 * kPx, nearest((117.0f + up) * kPx), seal.w, seal.h, *cast, seal.x, seal.y, 0, 0);
}

}  // namespace gfx::scenes
