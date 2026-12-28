#include "core/PictureId.h"
#include "gfx/pages/FindsPlace.h"

// The high lake of FINDS. Painted by tools/art/finds_lake.py.
namespace gfx::page {
namespace {

using namespace scenes;

constexpr Pose kLights[] = {{{310, 0, 2, 2}, {313, 0, 2, 2}, 160, 52}};
constexpr Pose kStars[] = {{{0, 1, 2, 2}, {310, 3, 2, 2}, 105, 44}};
constexpr Pose kMoon[] = {{{294, 74, 19, 19}, {294, 94, 19, 19}, 183, 29}};
constexpr Pose kCabin[] = {{{134, 0, 43, 36}, {178, 0, 43, 36}, 22, 75},
                           {{222, 0, 43, 36}, {266, 0, 43, 36}, 22, 75},
                           {{134, 37, 43, 36}, {178, 37, 43, 36}, 22, 75},
                           {{222, 37, 43, 36}, {266, 37, 43, 36}, 22, 75}};
constexpr Pose kStones[] = {{{44, 38, 49, 35}, {44, 74, 49, 35}, 244, 92},
                            {{94, 74, 49, 35}, {144, 74, 49, 35}, 244, 92},
                            {{194, 74, 49, 35}, {244, 74, 49, 35}, 244, 92}};
constexpr Pose kTelescope[] = {{{50, 110, 35, 31}, {86, 110, 35, 31}, 62, 116},
                               {{122, 110, 35, 31}, {158, 110, 35, 31}, 62, 116},
                               {{94, 38, 35, 32}, {0, 75, 35, 32}, 62, 115}};
constexpr Pose kBalloon[] = {{{4, 0, 25, 37}, {30, 0, 25, 37}, 250, 46}, {{56, 0, 25, 37}, {82, 0, 25, 37}, 250, 46}};
constexpr Pose kHare[] = {{{250, 110, 13, 15}, {264, 110, 13, 15}, 207, 109}};
constexpr Look kLooks[] = {
    // in the order of kFindRows
    {kLights, {{316, 0, 2, 2}, 160, 52}, {{0, 0, 0, 0}, 0, 0}, 0x7bd7ad, 0x7bd7ad},
    {kStars, {{313, 3, 2, 2}, 105, 44}, {{0, 0, 0, 0}, 0, 0}, 0xf7efde, 0xf7efde},
    {kMoon, {{230, 110, 19, 19}, 183, 29}, {{0, 0, 0, 0}, 0, 0}, 0xdecab5, 0xf7ebce},
    {kCabin, {{0, 38, 43, 36}, 22, 75}, {{250, 126, 52, 9}, 7, 111}, 0x503730, 0x3f272b},
    {kStones, {{0, 110, 49, 35}, 244, 92}, {{230, 136, 62, 9}, 247, 125}, 0x3c426a, 0xdac1ca},
    {kTelescope, {{194, 110, 35, 31}, 62, 116}, {{50, 142, 32, 8}, 55, 146}, 0x325188, 0x966c4f},
    {kBalloon, {{108, 0, 25, 37}, 250, 46}, {{0, 0, 0, 0}, 0, 0}, 0x9e5354, 0x804c41},
    {kHare, {{278, 110, 13, 15}, 207, 109}, {{292, 114, 13, 4}, 208, 124}, 0xdfc6ca, 0x948292},
};
enum { LIGHTS, STARS, MOON, CABIN, STONES, TELESCOPE, BALLOON, HARE };
constexpr uint8_t kBackToFront[kFindsAPlace] = {LIGHTS, STARS, MOON, BALLOON, CABIN, STONES, HARE, TELESCOPE};

Seen seen(const Thing& a) {
    Seen s = a.s;
    int k = 0;
    if (a.i == CABIN) {
        constexpr uint8_t kChimes[] = {1, 2, 3, 2, 1, 0, 0, 0, 0, 0};
        k = kChimes[(int)(a.t * 5.0f) % (int)sizeof(kChimes)];
    }
    if (a.i == STONES) {
        constexpr uint8_t kStrikes[] = {2, 1, 0, 2, 1, 2, 1, 2, 2, 1, 0, 0, 0, 0};
        k = kStrikes[(int)(a.t * 6.0f) % (int)sizeof(kStrikes)];
    }
    if (a.i == TELESCOPE) k = 1 + (sinf(a.t * 0.9f) > 0.0f);
    if (a.i == BALLOON) {
        s.off = {nearest(9.0f * sinf(a.t * 0.25f)) * kPx, nearest(3.0f * sinf(a.t * 0.7f)) * kPx};
        k = cosf(a.t * 0.7f) < -0.2f;
    }
    if (a.i == HARE) {
        constexpr float kEvery = 3.2f, kHop = 0.36f;
        const float u = a.t - floorf(a.t / kEvery) * kEvery;
        if (u < 2.0f * kHop) s.off.y = -nearest(7.0f * fabsf(sinf(kPi * u / kHop))) * kPx;
    }
    s.pose = a.look().poses[k];
    return s;
}

constexpr int kRays = 80, kRay = kWidth / kPx / kRays;   // art pixels a ray is wide
float hem(float x, float t) { return 51.0f + 5.0f * sinf(x * 0.021f + t * 0.35f) + 2.0f * sinf(x * 0.07f - t * 0.5f); }
float tall(float x, float t) {
    return 17.0f + 6.0f * sinf(x * 0.034f + t * 0.6f) + 4.0f * sinf(x * 0.31f + 3.0f * sinf(x * 0.05f + t * 0.3f));
}
void aurora(const Thing& a) {
    constexpr struct {
        float from, to;
        uint32_t c;
        float strong;
    } kBands[] = {{0.0f, 0.12f, 0x9cf0c4, 0.5f},
                  {0.12f, 0.45f, 0x4cc49c, 0.36f},
                  {0.45f, 0.75f, 0x5c98b8, 0.24f},
                  {0.75f, 1.1f, 0x9468c8, 0.2f}};
    for (int i = 0; i < kRays; ++i) {
        const float x = (float)(i * kRay), h = hem(x, a.t), up = tall(x, a.t);
        for (const auto& b : kBands) {
            const int y0 = nearest(h - up * b.to), y1 = nearest(h - up * b.from);
            a.cv.fill(i * kRay * kPx, y0 * kPx, kRay * kPx, (y1 - y0) * kPx, b.c, nearest(255.0f * b.strong * a.g));
        }
        if (a.picked) a.cv.fill(i * kRay * kPx, nearest(h) * kPx, kRay * kPx, kPx, kFindHalo, nearest(200.0f * a.g));
    }
}
void auroraMissing(const Thing& a) {
    constexpr int kFold = 10;
    for (int i = 0; i < kRays; ++i) {
        const int y = nearest(hem((float)(i * kRay), 0.0f));
        a.cv.fill(i * kRay * kPx, (y - kFold) * kPx, kRay * kPx, kFold * kPx, a.in.unfound, a.in.unfoundA / 2);
        if (a.picked) a.cv.fill(i * kRay * kPx, y * kPx, kRay * kPx, kPx, kFindHalo, 235);
    }
}

constexpr Spot kDots[] = {{66, 33}, {81, 30}, {94, 36}, {105, 44}, {110, 57}, {130, 59}, {129, 43}};
constexpr int kStarN = sizeof(kDots) / sizeof(kDots[0]);
void constellation(const Thing& a, bool found) {
    constexpr int kStep = 4;   // art pixels between the dots of a line
    if (found)
        for (int k = 0; k < kStarN; ++k) {
            const Spot p = kDots[k], q = k + 1 < kStarN ? kDots[k + 1] : kDots[3];   // the last closes on the fourth
            const float dx = (float)(q.x - p.x), dy = (float)(q.y - p.y), n = sqrtf(dx * dx + dy * dy);
            for (float d = 1.0f + (float)kStep; d < n; d += (float)kStep)
                a.cv.fill((p.x + nearest(dx * d / n)) * kPx, (p.y + nearest(dy * d / n)) * kPx, kPx, kPx, 0xb8b4e0,
                          nearest(150.0f * a.g));
        }
    for (int k = 0; k < kStarN; ++k) {
        const int x = kDots[k].x * kPx, y = kDots[k].y * kPx;
        if (!found) {
            a.cv.fill(x, y, 2 * kPx, 2 * kPx, a.picked ? kFindHalo : a.in.unfound, a.picked ? 210 : 2 * a.in.unfoundA);
            continue;
        }
        const float b = 0.5f + 0.5f * sinf(a.t * 2.2f + 1.7f * (float)k);
        if (a.picked) a.cv.fill(x - kPx, y - kPx, 4 * kPx, 4 * kPx, kFindHalo, 90);
        glow(a.cv, (float)kDots[k].x + 1.0f, (float)kDots[k].y + 1.0f, 2.0f + 2.0f * b, 2.0f + 2.0f * b, 0xd8d8ff,
             0.7f * b * a.g);
        a.cv.fill(x, y, 2 * kPx, 2 * kPx, 0xfcf4e0, nearest((150.0f + 105.0f * b) * a.g));
    }
}

void gone(const Thing& a) {
    if (a.i == LIGHTS) auroraMissing(a);
    else if (a.i == STARS) constellation(a, false);
    else missing(a);
}

void around(const Thing& a) {
    shadow(a);
    if (a.i == LIGHTS)
        for (int k = 0; k < 9; ++k) {
            const float n = (float)k, x = 92.0f + 15.0f * n + 5.0f * sinf(a.t * 0.5f + 2.3f * n);
            a.cv.fill(nearest(x) * kPx, (106 + k * 5 % 9) * kPx, (6 + k * 3 % 7) * kPx, kPx, 0x5cd0a8,
                      nearest((90.0f + 50.0f * sinf(a.t * 0.9f + 1.9f * n)) * a.g));
        }
    if (a.i == MOON) {
        const float r = 17.0f + 1.2f * sinf(a.t * 0.8f);
        glow(a.cv, 192.5f, 38.5f, r, r, 0xf0dcd0, 0.32f * a.g);
        for (int k = 0; k < 8; ++k) {
            constexpr int8_t kWide[] = {5, 3, 6, 4, 5, 3, 2, 2};
            const int w = kWide[k];
            a.cv.fill((192 - w + nearest(1.4f * sinf(a.t * 1.3f + 2.6f * (float)k))) * kPx, (103 + 2 * k) * kPx,
                      2 * w * kPx, kPx, 0xf8e8d0, nearest(200.0f * a.g));
        }
    }
    if (a.i == CABIN) {
        glow(a.cv, 37.0f, 113.0f, 16.0f, 3.6f, 0xffc880, (0.6f + 0.05f * sinf(a.t * 3.0f)) * a.g);
        glow(a.cv, 56.0f, 112.0f, 8.0f, 2.6f, 0xffc880, 0.5f * a.g);
        for (int k = 0; k < 5; ++k) {
            const float at = a.t * 0.22f + (float)k * 0.2f, u = at - floorf(at), r = 1.4f + 2.0f * u;
            const float x = 53.5f + 8.0f * u * u + 1.6f * sinf(5.0f * u), y = 73.0f - 20.0f * u;
            a.cv.fill(nearest(x - r) * kPx, nearest(y - r) * kPx, nearest(2.0f * r) * kPx, nearest(2.0f * r) * kPx,
                      0xd0c4dc, nearest(150.0f * (1.0f - u) * a.g), kPx);
        }
    }
    if (a.i == STONES && a.s.pose.ink.x == a.look().poses[2].ink.x && a.s.pose.ink.y == a.look().poses[2].ink.y)
        for (const Spot p : {Spot{250, 109}, {268, 104}, {285, 110}})
            glow(a.cv, (float)p.x, (float)p.y, 8.0f, 9.0f, 0x9cf0dc, 0.4f * a.g);
}

void there(const Thing& a) {
    if (a.i == LIGHTS) aurora(a);
    else if (a.i == STARS) constellation(a, true);
    else stands(a);
    if (a.i == TELESCOPE) {
        const float b = sinf(a.t * 2.0f);
        if (b > 0.0f) glow(a.cv, 94.0f, 120.0f, 1.0f + 4.0f * b, 1.0f + 4.0f * b, 0xfff4d8, 0.8f * b * a.g);
    }
}

}   // namespace

const FindScene kFindsLake = {core::unit::FindsLake,
                              kLooks,
                              kBackToFront,
                              0x1a2046,
                              0x2e3866,
                              84,
                              92,
                              seen,
                              gone,
                              around,
                              there,
                              {{85, 105, 7}, {110, 108, 6}, {140, 104, 8}, {170, 110, 7}, {195, 106, 6}}};

}   // namespace gfx::page
