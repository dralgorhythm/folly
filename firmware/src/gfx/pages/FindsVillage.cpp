#include "gfx/pages/FindsPlace.h"

#if DBOY_FINDS
// The village of FINDS, on a rise, from the corner of a garden. Painted by tools/art/finds_village.py
namespace gfx::page {
namespace {

using namespace scenes;

constexpr Pose kBells[] = {{{4, 0, 18, 54}, {23, 0, 18, 54}, 96, 46}, {{208, 90, 7, 7}, {0, 0, 0, 0}, 99, 69}, {{216, 90, 7, 7}, {0, 0, 0, 0}, 100, 69}, {{208, 98, 7, 7}, {0, 0, 0, 0}, 101, 69}, {{216, 98, 7, 7}, {0, 0, 0, 0}, 102, 69}, {{304, 99, 7, 7}, {0, 0, 0, 0}, 103, 69}};
constexpr Pose kBridge[] = {{{109, 102, 31, 14}, {141, 110, 31, 14}, 155, 107}};
constexpr Pose kWindmill[] = {{{179, 65, 22, 24}, {202, 65, 22, 24}, 273, 61}, {{90, 78, 20, 23}, {111, 78, 20, 23}, 274, 62}, {{300, 51, 18, 23}, {300, 75, 18, 23}, 275, 62}, {{132, 78, 20, 23}, {225, 78, 20, 23}, 274, 62}, {{299, 26, 20, 24}, {46, 78, 20, 24}, 274, 61}, {{251, 0, 22, 25}, {274, 0, 22, 25}, 273, 60}, {{297, 0, 22, 25}, {251, 26, 22, 25}, 273, 60}, {{274, 26, 24, 25}, {156, 39, 24, 25}, 272, 60}, {{181, 39, 24, 25}, {206, 39, 24, 25}, 272, 60}, {{231, 52, 22, 25}, {254, 52, 22, 25}, 273, 60}, {{277, 52, 22, 25}, {0, 55, 22, 25}, 273, 60}, {{23, 55, 22, 25}, {156, 65, 22, 25}, 273, 60}};
constexpr Pose kBus[] = {{{231, 39, 18, 10}, {67, 120, 18, 10}, 189, 109}};
constexpr Pose kWheat[] = {{{42, 103, 66, 16}, {174, 109, 66, 16}, 253, 93}, {{241, 118, 66, 16}, {0, 0, 0, 0}, 253, 93}};
constexpr Pose kWashing[] = {{{61, 0, 94, 38}, {156, 0, 94, 38}, 22, 107}, {{0, 81, 20, 18}, {21, 81, 20, 18}, 28, 112}, {{46, 55, 14, 20}, {246, 78, 14, 20}, 54, 113}, {{261, 78, 18, 20}, {280, 78, 18, 20}, 81, 113}};
constexpr Pose kRug[] = {{{179, 90, 28, 18}, {246, 99, 28, 18}, 258, 128}};
constexpr Pose kStall[] = {{{153, 91, 20, 18}, {0, 100, 20, 18}, 234, 100}};
constexpr Look kLooks[] = {   // in the order of kFindRows
    {kBells, {{42, 0, 18, 54}, 96, 46}, {{0, 0, 0, 0}, 0, 0}, 0x857078, 0xefb65a},
    {kBridge, {{109, 117, 31, 14}, 155, 107}, {{0, 0, 0, 0}, 0, 0}, 0x856b77, 0x645166},
    {kWindmill, {{67, 78, 22, 24}, 273, 61}, {{0, 0, 0, 0}, 0, 0}, 0x7b5c6f, 0x977883},
    {kBus, {{86, 120, 18, 10}, 189, 109}, {{224, 102, 20, 4}, 190, 119}, 0xcb8161, 0xb17255},
    {kWheat, {{0, 120, 66, 16}, 253, 93}, {{0, 0, 0, 0}, 0, 0}, 0x573d42, 0x9c7d63},
    {kWashing, {{61, 39, 94, 38}, 22, 107}, {{0, 0, 0, 0}, 0, 0}, 0xd1a390, 0x9c838a},
    {kRug, {{275, 99, 28, 18}, 258, 128}, {{0, 0, 0, 0}, 0, 0}, 0x306472, 0xcea585},
    {kStall, {{21, 100, 20, 18}, 234, 100}, {{141, 125, 32, 6}, 236, 117}, 0x694649, 0x83524a},
};
enum { BELLS, BRIDGE, WINDMILL, LAST_BUS, WHEAT, WASHING, RUG, LUCKY_DIP };
constexpr uint8_t kBackToFront[kFindsAPlace] = {WHEAT, WINDMILL, BELLS, BRIDGE, LAST_BUS, LUCKY_DIP, WASHING, RUG};
constexpr int kSails = sizeof(kWindmill) / sizeof(kWindmill[0]);   // its poses: a quarter turn

// The road from the garden's side up to the first houses, as the bus drives it: how far it has come of kRoad, in screen pixels, and how high the road is there
constexpr float kRoad = 212.0f, kBrook = 126.0f;   // ... and how far from the houses it still is, when the brook is in its way
Spot onTheRoad(float to) {
    constexpr float kHump = 14.0f, kHumpAt = 91.0f, kHumpHalf = 45.0f;   // the bridge
    const float u = (to - kHumpAt) / kHumpHalf, up = fabsf(u) < 1.0f ? kHump * (0.5f + 0.5f * cosf(kPi * u)) : 0.0f;
    return {-nearest(to), -nearest(to * 0.11f + up)};
}

Seen seen(const Thing& a) {
    Seen s = a.s;
    if (a.i == WINDMILL) s.pose = a.look().poses[(int)(a.t * 5.0f) % kSails];
    if (a.i == LAST_BUS) {
        const bool open = a.there >> BRIDGE & 1;   // without the bridge it stays on the houses' side
        bool back = false;
        const float from = open ? 0.0f : kBrook;
        s.off = onTheRoad(from + (float)wanders(a.t * 11.0f, kRoad - from, back));
        if (back) s.flip = Canvas::kMirror;
    }
    return s;
}

// Hung by its upper edge, the wind in it: a strip of rows at a time, the lower the further to the side. `rim`: the line round the picked one, drawn first
void hangs(const Thing& a, const Pose& p, float wind, float far, bool rim = false) {
    constexpr int kRows = 2;
    if (!rim && a.picked && a.g >= 1.0f) hangs(a, p, wind, far, true);
    for (int y = 0; y < p.ink.h; y += kRows) {
        const int h = p.ink.h - y < kRows ? p.ink.h - y : kRows;
        const float u = (float)(y + kRows) / (float)p.ink.h;
        const int off = nearest(far * u * sinf(wind - 1.2f * u));
        if (!rim) { ink(a, {{p.ink.x, (int16_t)(p.ink.y + y), p.ink.w, (int16_t)h}, {}, p.x, (int16_t)(p.y + y)}, {off, 0}); continue; }
        const Figure strip{p.flat.x, (int16_t)(p.flat.y + y), p.flat.w, (int16_t)h};
        for (const Spot d : {Spot{-kPx, 0}, {kPx, 0}, {0, kPx}}) put(a, strip, p.x * kPx + off + d.x, (p.y + y) * kPx + d.y, kFindHalo, 255);
    }
}

// A light that goes across the wheat, down its rows
void ripens(const Thing& a) {
    constexpr int kFar = 150, kBand[] = {17, 7};   // art pixels: from one light to the next; how wide, and its middle
    const Pose& lit = a.look().poses[1];
    const float at = a.t * 16.0f;
    const int x0 = (int)(at - floorf(at / kFar) * kFar) - 20;
    for (int y = 0; y < lit.ink.h; ++y)
        for (const int w : kBand) {
            const int from = x0 - 2 * y - w / 2, l = from < 0 ? 0 : from, r = from + w > lit.ink.w ? lit.ink.w : from + w;
            if (r > l) a.cv.figure((lit.x + l) * kPx, (lit.y + y) * kPx, r - l, 1, a.sheet, lit.ink.x + l, lit.ink.y + y, a.look().own, a.look().ownLit, 0, nearest(140.0f * a.g));
        }
}

void gone(const Thing& a) { missing(a, a.i == WASHING ? 0xf : 1); }

void around(const Thing& a) {
    constexpr uint32_t kLamp = 0xffe0a0;
    shadow(a);
    const Look& l = a.look();
    if (a.i == LAST_BUS) {   // its lights go before it
        const float x = (float)(l.poses[0].x + (a.s.flip ? l.poses[0].ink.w + 6 : -6)) + (float)a.s.off.x / kPx;
        glow(a.cv, x, 117.0f + (float)a.s.off.y / kPx, 8.0f, 2.4f, kLamp, 0.34f * a.g);
    }
    if (a.i == LUCKY_DIP) glow(a.cv, 244.0f, 119.0f, 15.0f, 3.4f, 0xffc070, 0.30f * a.g);
    if (a.i == BRIDGE)   // the evening on the brook, on its way down
        for (int k = 0; k < 6; ++k) {   // count-ok: as many as there is room for
            const float at = a.t * 0.16f + (float)k * 0.167f, u = at - floorf(at), y = 121.0f + 27.0f * u;
            const float x = 176.0f - (y - 108.0f) * 0.9f + 3.0f * sinf(y * 0.35f);
            a.cv.fill(nearest((x - 2.0f - 2.0f * u) * kPx), nearest(y * kPx), nearest((3.0f + 5.0f * u) * kPx), kPx, 0xc87870, nearest(200.0f * a.g * sinf(kPi * u)));
        }
}

void there(const Thing& a) {
    const Look& l = a.look();
    if (a.i == RUG) { hangs(a, l.poses[0], a.t * 1.7f, 4.0f); return; }
    if (a.i == WASHING) {
        constexpr int kHung = 3;
        ink(a, l.poses[0]);
        for (int k = 1; k <= kHung; ++k) hangs(a, l.poses[k], a.t * 1.7f + (float)k, 6.0f);
        return;
    }
    stands(a);
    if (a.i == BELLS) ink(a, l.poses[3 + nearest(2.0f * sinf(a.t * 3.0f))]);   // count-ok: five places, straight down the middle one
    if (a.i == WHEAT) ripens(a);
    if (a.i == LUCKY_DIP) {
        constexpr uint32_t kBalls[] = {0xc85444, 0x3c8c84, 0xf4e4c4, 0x54344a};
        float turn = a.t * 1.6f;
        for (const uint32_t c : kBalls) { a.cv.fill(nearest((242.5f + 4.0f * cosf(turn)) * kPx), nearest((108.0f + 1.2f * sinf(turn)) * kPx), 2 * kPx, 2 * kPx, c, nearest(255.0f * a.g)); turn += 0.5f * kPi; }
        for (int k = 0; k < 3; ++k) glow(a.cv, 236.0f + 8.0f * (float)k, 107.0f + (float)(k == 1), 4.0f, 4.0f, 0xffc070, (0.22f + 0.16f * sinf(a.t * 2.0f - (float)k)) * a.g);   // count-ok: its lanterns
    }
}

}  // namespace

const FindScene kFindsVillage = {core::unit::FindsVillage, kLooks, kBackToFront, 0x181830, 0x141c30, 87, 92, seen, gone, around, there};

}  // namespace gfx::page
#endif
