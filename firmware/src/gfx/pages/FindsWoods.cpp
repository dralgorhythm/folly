#include "core/PictureId.h"
#include "gfx/pages/FindsPlace.h"

// The woods of FINDS. Painted by tools/art/finds_woods.py.
namespace gfx::page {
namespace {

using namespace scenes;

constexpr Pose kOwl[] = {{{205, 34, 10, 12}, {205, 47, 10, 12}, 233, 49},
                         {{42, 52, 10, 12}, {309, 64, 10, 12}, 233, 49},
                         {{188, 66, 10, 12}, {230, 82, 10, 12}, 233, 49},
                         {{150, 83, 10, 12}, {24, 86, 10, 12}, 233, 49}};
constexpr Pose kSwing[] = {{{4, 0, 17, 51}, {22, 0, 17, 51}, 211, 66}};
constexpr Pose kFireflies[] = {{{317, 0, 2, 2}, {0, 1, 2, 2}, 150, 90}};
constexpr Pose kTent[] = {{{219, 0, 48, 31}, {268, 0, 48, 31}, 15, 109},
                          {{219, 32, 48, 31}, {268, 32, 48, 31}, 15, 109},
                          {{58, 34, 48, 31}, {107, 34, 48, 31}, 15, 109}};
constexpr Pose kCampfire[] = {{{164, 82, 41, 14}, {42, 83, 41, 14}, 70, 131},
                              {{247, 64, 41, 16}, {42, 66, 41, 16}, 70, 129},
                              {{0, 70, 41, 15}, {247, 81, 41, 15}, 70, 130},
                              {{0, 52, 41, 17}, {205, 64, 41, 17}, 70, 128}};
constexpr Pose kMilo[] = {{{58, 0, 22, 33}, {81, 0, 22, 33}, 124, 114},
                          {{104, 0, 22, 33}, {127, 0, 22, 33}, 124, 114},
                          {{150, 0, 22, 33}, {173, 0, 22, 33}, 124, 114}};
constexpr Pose kFrog[] = {{{164, 66, 23, 13}, {289, 81, 23, 13}, 178, 115},
                          {{206, 82, 23, 13}, {126, 83, 23, 13}, 178, 115},
                          {{0, 86, 23, 13}, {289, 95, 23, 13}, 178, 115}};
constexpr Pose kFox[] = {{{289, 64, 19, 16}, {84, 66, 19, 16}, 284, 117},
                         {{104, 66, 19, 16}, {124, 66, 19, 16}, 284, 117}};
constexpr Look kLooks[] = {
    // in the order of kFindRows
    {kOwl, {{230, 95, 10, 12}, 233, 49}, {{0, 0, 0, 0}, 0, 0}, 0x191421, 0x785441},
    {kSwing, {{40, 0, 17, 51}, 211, 66}, {{0, 0, 0, 0}, 0, 0}, 0xbb6858, 0x622c38},
    {kFireflies, {{317, 3, 2, 2}, 150, 90}, {{0, 0, 0, 0}, 0, 0}, 0xeff39c, 0xeff39c},
    {kTent, {{156, 34, 48, 31}, 15, 109}, {{152, 97, 38, 7}, 13, 137}, 0x569692, 0x337475},
    {kCampfire, {{84, 83, 41, 14}, 70, 131}, {{0, 0, 0, 0}, 0, 0}, 0x524f65, 0x382828},
    {kMilo, {{196, 0, 22, 33}, 124, 114}, {{126, 97, 25, 8}, 120, 147}, 0xd3c0c0, 0x6e5554},
    {kFrog, {{206, 96, 23, 13}, 178, 115}, {{0, 0, 0, 0}, 0, 0}, 0x598455, 0x918d60},
    {kFox, {{144, 66, 19, 16}, 284, 117}, {{241, 97, 22, 4}, 285, 133}, 0xd5885c, 0xc47a51},
};
enum { OWL, SWING, FIREFLIES, TENT, CAMPFIRE, MILO, FROG, FOX };
constexpr uint8_t kBackToFront[kFindsAPlace] = {OWL, SWING, FOX, TENT, FROG, CAMPFIRE, MILO, FIREFLIES};
constexpr uint32_t kFire = 0xff9c50;

// Which of its `n` poses, by its own time.
int turn(float t, float perSecond, int n) { return (int)(t * perSecond) % n; }

Seen seen(const Thing& a) {
    Seen s = a.s;
    int k = 0;
    if (a.i == OWL) {
        constexpr uint8_t kLooks[] = {0, 3, 1, 1, 0, 3, 2, 2};
        k = kLooks[turn(a.t, 2.5f, sizeof(kLooks))];
    }
    if (a.i == TENT) k = 1 + nearest(sinf(a.t * 1.6f));
    if (a.i == CAMPFIRE) k = turn(a.t, 7.0f, 4);
    if (a.i == MILO) k = 1 + nearest(sinf(a.t * 2.2f));
    if (a.i == FROG) {
        constexpr uint8_t kCroaks[] = {1, 0, 1, 0, 2, 0};
        k = kCroaks[turn(a.t, 2.4f, sizeof(kCroaks))];
    }
    if (a.i == FOX) k = sinf(a.t * 1.8f) > 0.0f;
    s.pose = a.look().poses[k];
    return s;
}

struct Fly {
    float x, y, lit;
};   // in art pixels; 0..1
constexpr int kFlies = 12;
Fly fly(int k, float t) {
    const float n = (float)k;
    return {124.0f + 12.4f * n + 7.0f * sinf(t * 0.5f + 2.1f * n),
            84.0f + (float)(k * 37 % 30) + 5.0f * sinf(t * 0.7f + 1.3f * n), 0.5f + 0.5f * sinf(t * 1.7f + 2.4f * n)};
}
void flies(const Thing& a, bool found) {
    constexpr uint32_t kOn = 0xf0f4a0, kOff = 0x8c9058, kHalo = 0xd8e868;
    for (int k = 0; k < kFlies; ++k) {
        const Fly f = fly(k, a.t);
        const int x = nearest(f.x * kPx), y = nearest(f.y * kPx);
        // small: twice as strong
        if (!found) {
            a.cv.fill(x, y, 2 * kPx, 2 * kPx, a.picked ? kFindHalo : a.in.unfound, a.picked ? 210 : 2 * a.in.unfoundA);
            continue;
        }
        glow(a.cv, f.x + 1.0f, f.y + 1.0f, 2.0f + 2.4f * f.lit, 2.0f + 2.2f * f.lit, kHalo,
             (0.1f + 0.7f * f.lit) * a.g);
        if (a.picked) a.cv.fill(x - kPx, y - kPx, 4 * kPx, 4 * kPx, kFindHalo, 70);
        a.cv.fill(x, y, 2 * kPx, 2 * kPx, mix(kOn, kOff, nearest(255.0f * f.lit)), nearest(255.0f * a.g));
    }
}

void gone(const Thing& a) {
    if (a.i == FIREFLIES) flies(a, false);
    else missing(a);
}

void around(const Thing& a) {
    shadow(a);
    if (a.i == TENT) glow(a.cv, 41.0f, 138.0f, 19.0f, 3.6f, 0xffc070, (0.34f + 0.08f * sinf(a.t * 1.6f)) * a.g);
    if (a.i == CAMPFIRE) {
        const float g = 1.0f + 0.05f * sinf(a.t * 9.0f) + 0.03f * sinf(a.t * 23.0f);
        glow(a.cv, 98.0f, 143.0f, 54.0f * g, 9.0f * g, kFire, 0.5f * a.g);
        glow(a.cv, 98.0f, 134.0f, 22.0f * g, 17.0f * g, kFire, 0.24f * a.g);
    }
    if (a.i == FROG) {
        constexpr int kDots = 20;
        const float u = a.t * 0.6f - floorf(a.t * 0.6f), rx = 13.0f + 18.0f * u, ry = 2.6f + 3.4f * u;
        for (int k = 0; k < kDots; ++k) {
            const float r = 2.0f * kPi * (float)k / (float)kDots;
            a.cv.fill(nearest((190.0f + rx * cosf(r)) * kPx), nearest((126.0f + ry * sinf(r)) * kPx), 3 * kPx, kPx,
                      0xd08478, nearest(170.0f * (1.0f - u) * a.g));
        }
    }
    if (a.i == FIREFLIES)
        for (int k = 0; k < kFlies; ++k) {
            const Fly f = fly(k, a.t);
            if (f.x > 134.0f && f.x < 254.0f)
                a.cv.fill(nearest(f.x * kPx), nearest((124.0f + (112.0f - f.y) * 0.18f) * kPx), 2 * kPx, kPx, 0xc8cc88,
                          nearest(150.0f * f.lit * a.g));
        }
}

void there(const Thing& a) {
    if (a.i == FIREFLIES) {
        flies(a, true);
        return;
    }
    if (a.i == SWING) {
        hangs(a, a.look().poses[0], a.t * 1.7f, 36.0f, 0.0f);
        return;
    }
    stands(a);
    if (a.i == CAMPFIRE)
        for (int k = 0; k < 5; ++k) {
            const float at = a.t * 0.5f + (float)k * 0.21f, u = at - floorf(at);
            a.cv.fill(nearest((97.0f + 4.0f * sinf(5.0f * u + 2.0f * (float)k)) * kPx),
                      nearest((130.0f - 26.0f * u) * kPx), kPx, kPx, 0xffc070, nearest(230.0f * (1.0f - u) * a.g));
        }
}

}   // namespace

const FindScene kFindsWoods = {core::unit::FindsWoods,
                               kLooks,
                               kBackToFront,
                               0x181830,
                               0x141c30,
                               92,
                               92,
                               seen,
                               gone,
                               around,
                               there,
                               {{120, 103, 6}, {166, 104, 6}, {150, 122, 7}, {200, 126, 8}, {225, 118, 6}}};

}   // namespace gfx::page
