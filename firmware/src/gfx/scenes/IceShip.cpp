#include <string.h>

#include "gfx/SheetRoom.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// ICE's place. The sky and the ice are the backdrop, the ship and the seal figures of its cast, and so are the old cracks once more, to be lit; the new
// crack, and the snow we stand on, are drawn.
namespace gfx::scenes {
namespace {

constexpr int kAcross = kWidth / kPx, kIce = 80, kOurs = 150, kBow = 98;   // the first row of the ice, the row where the crack gets to us, and its column
constexpr Figure kHull = {0, 1, 128, 84}, kSeal[] = {{200, 1, 56, 30}, {200, 33, 56, 30}};
constexpr int kOld = 108, kFrom = 82, kRows = 74, kHalf = kAcross / 2;   // the row the old cracks are kept from; the sheet's first row on the page, and its size
enum Ink : uint8_t { GLOW = 5, OLD = 8, CORE = 11 };   // the brighter over the duller; a glow has 3 steps, an old crack too, a new one 5
constexpr int kKnees = 12, kRuns = 4;                // the bends of the new one; how many hits are on their way at once
struct Knee { uint8_t at; int8_t lean; };            // of 200 on its way; and how far to the side
constexpr Knee kBends[kKnees + 1] = {{0, 0}, {12, 7}, {30, -6}, {38, 2}, {62, -11}, {76, 8}, {90, 3}, {118, 12}, {128, -4}, {152, -12}, {166, 6}, {188, -5}, {200, 0}};
struct Yard { int8_t mast; uint8_t up, half; };      // of the ship, in units of her own: 136 is her length
constexpr Yard kYards[] = {{27, 66, 10}, {27, 52, 14}, {27, 36, 17}, {-1, 74, 11}, {-1, 58, 15}, {-1, 40, 19}, {-31, 55, 9}, {-31, 42, 12}};
constexpr struct { int8_t at; uint8_t top; } kMasts[] = {{27, 80}, {-1, 88}, {-31, 68}};
constexpr uint32_t kSnow = 0xe4f0ec, kWhite = 0xfcfffa;

struct State { float far, bend, echo, shore, width, keep, tone, wet; };   // as Ice starts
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
    for (int i = 0; i < 8; ++i) (&s.far)[i] += ((&to.far)[i] - (&s.far)[i]) * way;   // count-ok: the knobs

    const float size = 0.84f * powf(0.286f, s.far), hit = ringing(moves, 20.0f, 100.0f);
    const float hullX = 118.0f - 6.0f * s.far, hullY = (float)kIce + 2.0f + 25.8f * size, y0 = hullY + 3.0f * size, x0 = hullX + 4.0f * size;
    const float crossMs = 90.0f + 400.0f * s.far, backMs = to.shoreMs;   // the lows leave later and go slower

    // The ice is a sheet worked out anew for each picture. The shock under all of it comes first: every old crack lights as it passes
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
        const uint8_t clear = (uint8_t)((cast->px[0] & 15) * 17), line = cast->px[0] >> 4;   // count-ok: two to a byte
        for (int y = kOld; y < kFrom + kRows; ++y) {
            const uint8_t* const from = cast->stored(y);
            for (int x = 0; x < kHalf; ++x) {
                const uint8_t b = from[x];
                if (b == clear) continue;
                const float dx = ((float)(2 * x) - hullX) / kFlat, dy = (float)y - hullY, behind = kReach * ran - sqrtf(dx * dx + dy * dy);
                const int lit = nearest(3.0f * stays * (behind < 0.0f ? 1.0f + behind * 0.09f : 1.0f - behind * 0.016f));
                if (lit > 0) for (int k = 0; k < 2; ++k) if ((b >> (4 * k) & 15) == line) run(2 * x + k, 2 * x + k + 1, y, (uint8_t)(OLD - 1 + lit));   // count-ok: two to a byte
            }
        }
    }

    // the crack to us, and with ECHO another back to her. Between the hits it is a pale hairline; the white point and the lane's colour behind it are the hit
    const auto crack = [&](float fromX, float there, bool back, float strong) {
        if (strong < 0.02f) return;
        const int end = nearest(between(y0, (float)kOurs, unit(0.3f + 0.9f * strong)));
        int last = -1, n = 0, twig = 0, twigX = 0, out = 1;
        for (int y = nearest(back ? between((float)kOurs, y0, s.echo * (1.75f - 0.75f * s.echo)) : y0); y < (back ? kOurs : end); ++y) {   // (how far back it gets is ECHO)
            const float v = sqrtf(fmaxf((float)y - y0, 0.0f) / ((float)kOurs - y0)), at = 200.0f * powf(v, 1.333f);   // how far along it is: v by time, `at` by its bends
            const auto bend = [&](int k) { return kBends[back ? kKnees - k : k]; };
            const auto when = [&](int k) { return (float)(back ? 200 - bend(k).at : bend(k).at); };
            const int was = n;
            while (n < kKnees - 1 && at >= when(n + 1)) ++n;
            const float lean = between((float)bend(n).lean, (float)bend(n + 1).lean, (at - when(n)) / (when(n + 1) - when(n)));
            const int x = nearest(fromX + (there - fromX) * v * v + lean * (0.08f + 0.1f * v + s.bend * (0.4f + 1.1f * v * v) * (1.0f - 0.3f * s.width)));
            if (last < 0) last = x;
            const int a = x < last ? x : last, wide = (x < last ? last - x : x - last) + 1;
            float tip = 0.0f, low = 0.0f;
            for (int i = 0; i < kRuns; ++i) {
                const float age = (float)moves.past[i] - (back ? crossMs + backMs : 0.0f), q = back ? 1.0f - v : v;
                const float since = age - q * crossMs, slow = age - (0.35f + 1.15f * q) * crossMs;
                if (since >= 0.0f) tip = fmaxf(tip, expf(-since * (1.0f / 110.0f)));
                if (slow >= 0.0f) low = fmaxf(low, expf(-slow * (1.0f / 190.0f)));
            }
            const uint8_t core = (uint8_t)(CORE + nearest(4.0f * tip * strong));
            const int soft = nearest((2.0f + 7.0f * v + 5.0f * (1.0f - s.tone)) * low * strong), thick = tip > 0.3f + 0.7f * (1.0f - s.tone) ? (v > 0.5f) + (v > 0.8f) : 0;
            if (soft) run(a - soft, a + wide + soft, y, (uint8_t)(GLOW + nearest(2.0f * low)));
            run(a, a + wide + thick, y, core);
            if (n != was && n % 3 == 1) twig = 3 + nearest(5.0f * v), twigX = last, out = x > last ? 1 : -1;   // a fork that goes on where the crack turns
            if (twig > 0) {
                const int step = 1 + nearest(3.0f * v);
                run(out > 0 ? twigX : twigX - step + 1, out > 0 ? twigX + step : twigX + 1, y, core);
                twigX += out * step;
                --twig;
            }
            last = x;
        }
    };
    const float landing = 154.0f + 52.0f * s.shore, left = (float)kBow - 44.0f * s.width, right = (float)kBow + 42.0f * s.width;
    // the left ear's and the right one's: they are one until WIDTH takes them apart
    crack(x0, left, false, s.wet);
    if (s.width > 0.02f) crack(x0 + 6.0f * s.width, right, false, s.wet);
    crack(x0 + 34.0f * size, landing, true, s.wet * unit(16.0f * s.echo));

    // its colours: with WET they stand off the ice
    px[0] = 0 | 1 << 4;   // the sheet's keys (gfx/Cast.h): nothing here has them
    px[1] = 2 | 3 << 4;
    const auto ink = [&](int i, uint32_t c, float on) { gIce.pal[i] = rgb565(mix(c, 0x3a7484, nearest(255.0f * on * (0.12f + 0.88f * s.wet)))); };
    const auto dulled = [&](uint32_t c) { return mix(0x1c3c9c, c, nearest(235.0f * (1.0f - s.tone))); };   // TONE
    for (int i = 0; i < 3; ++i) ink(GLOW + i, dulled(mix(kWhite, lane, 34)), 0.5f + 0.25f * (float)i), ink(OLD + i, dulled(mix(lane, kWhite, 50)), 0.5f + 0.25f * (float)i);   // count-ok: three steps
    for (int i = 0; i < 5; ++i) ink(CORE + i, dulled(kWhite), 0.5f + 0.125f * (float)i);   // count-ok: five
    gIce.px = px;
    gIce.w = kAcross;
    gIce.h = kRows + 1;
    gIce.art = kPx;
    gIce.live = true;
    ++gIce.hash;   // another picture
    cv.figure(0, kFrom * kPx, kAcross, kRows, gIce, 0, 1, 0, 0);

    // the ship: a hit throws her up a little. Her hull is a figure; her masts and yards are drawn, so that none is lost as she gets smaller
    const float k = size * (1.0f / 0.88f), keel = hullY - 3.0f * hit * size;
    const auto bar = [&](float x, float up_, float w, float h, uint32_t c) { cv.fill(nearest((hullX + (x - 0.5f * w) * size) * kPx), nearest((keel - up_ * size) * kPx), nearest(fmaxf(w * size, 1.0f) * kPx), nearest(fmaxf(h * size, 1.0f) * kPx), c); };
    for (const auto& m : kMasts) bar((float)m.at, (float)m.top, 2.2f, (float)m.top - 10.0f, 0x201a20);
    for (const Yard& y : kYards) {
        bar((float)y.mast, (float)y.up + 1.0f, 2.0f * (float)y.half, 3.6f, 0xb8a890);
        bar((float)y.mast, (float)y.up + 2.0f, 2.0f * (float)y.half, 1.0f, 0xf4f0e0);
    }
    // the pennant at her tallest mast is in the lane's colour. It flies while the lane sounds and a little after, so she is never a picture of a ship
    for (int i = 0; i < 4; ++i) {   // count-ok: its pieces, each a little later than the one before
        const float in = 3.0f * (float)i;
        bar(3.0f + in, (float)kMasts[1].top + 0.15f * in * swaying(moves.runMs / 66u * 66u, 1300, -0.25f * in), 3.0f, 5.0f - 0.3f * in, lane);
    }
    cv.figure(nearest((hullX - 58.0f * k) * kPx), nearest((keel - 79.0f * k) * kPx), kHull.w, kHull.h, *cast, kHull.x, kHull.y, lane, mix(0xfff0c0, 0xf0c070, nearest(255.0f * hit)), 0, 255, 0, 0, nearest(256.0f * k));

    // our side: KEEP LOW is how high its ice stands. What sends a crack back is a wall of it: as tall as ECHO, as far along as SHORE is late
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    const float up = 3.0f - 15.0f * s.keep;
    static constexpr struct { uint8_t down; uint32_t c; } kLayers[] = {{0, kSnow}, {2, 0x9cc4c8}, {5, 0x90c0c0}, {20, 0x5c98a4}, {100, 0}};
    static constexpr uint8_t kWall[] = {4, 9, 8, 17, 15, 13, 24, 22, 19, 15, 20, 18, 12, 14, 10, 6, 3};   // count-ok: its height, a step three wide
    const int wallAt = nearest(landing) - 25;
    const auto topOf = [&](int layer, int x) {
        const int in = x < wallAt ? -1 : (x - wallAt) / 3;
        const float d = (float)kLayers[layer].down - (layer < 3 && in >= 0 && in < (int)sizeof kWall ? (float)kWall[in] * s.echo : 0.0f);   // count-ok: the layers it is made of
        return (int16_t)(nearest(edgeAt(x) + up + d * (d > 5.0f ? 1.0f + 0.4f * s.keep : 1.0f)) * kPx); };
    for (int x = 0; x < kAcross; ++x) hi[x] = topOf(0, x), pick[x] = 0;
    for (int i = 0; kLayers[i].c; ++i) {
        for (int x = 0; x < kAcross; ++x) lo[x] = hi[x], hi[x] = topOf(i + 1, x);
        cv.columns(0, lo, hi, pick, kAcross, kLayers[i].c, 0, kPx);
    }
    // what lands throws up a little ice, and so does what sets off again
    const auto chips = [&](float x, float since, float strong) {
        if (since <= 0.0f || since >= 550.0f || strong < 0.05f) return;
        for (int i = 0; i < 9; ++i) {   // count-ok: chips
            const float t = since * 0.001f, y = (float)kOurs + up - (float)(86 + i * 85 % 115) * t * (0.4f + 0.6f * strong) + 330.0f * t * t;   // count-ok: art pixels a second
            const int big = (1 + (i % 3 == 0)) * kPx;
            if (y < (float)kOurs + up + 4.0f) cv.fill(nearest((x + (float)(i * 79 % 190 - 95) * t) * kPx), nearest(y * kPx), big, big, i % 3 ? kWhite : lane, alphaOf(strong));
        }
    };
    const float landed = (float)moves.past[0] - crossMs;
    chips(left, landed, s.wet);
    if (s.width > 0.02f) chips(right, landed, s.wet);
    chips(landing, landed - backMs, s.wet * s.echo);
    const Figure& seal = kSeal[ringing(moves, 60.0f, 260.0f) > 0.45f];
    cv.figure(226 * kPx, nearest((117.0f + up) * kPx), seal.w, seal.h, *cast, seal.x, seal.y, 0, 0);
}

}  // namespace gfx::scenes
