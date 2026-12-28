#include "core/PictureId.h"
#include "gfx/pages/FindsPlace.h"

// The beach of FINDS. Painted by tools/art/finds_beach.py.
namespace gfx::page {
namespace {

using namespace scenes;

constexpr uint32_t kRed = 0xb04c48, kPaleBow = 0xc8b0b4, kString = 0xc8a8a0, kGlow = 0x90e8d8, kBeam = 0xffe0a8,
                   kTrack = 0x6c5850;
constexpr int kMirroredA = 87, kPickedLineA = 130;   // of 255: a likeness in the water; what is too thin for an outline

constexpr Pose kLighthouse[] = {{{4, 0, 17, 35}, {22, 0, 17, 35}, 280, 33}};
constexpr Pose kKite[] = {{{58, 0, 23, 33}, {82, 0, 23, 33}, 185, 31}};
constexpr Pose kSailboat[] = {{{90, 65, 18, 13}, {126, 66, 18, 13}, 62, 75}};
constexpr Pose kTurtle[] = {{{216, 66, 25, 11}, {0, 67, 25, 11}, 64, 115},
                            {{0, 79, 25, 9}, {125, 80, 25, 9}, 64, 117},
                            {{164, 66, 25, 12}, {190, 66, 25, 12}, 64, 114}};
constexpr Pose kBuoy[] = {{{110, 34, 15, 22}, {26, 36, 15, 22}, 249, 79},
                          {{26, 59, 15, 21}, {42, 59, 15, 21}, 249, 79},
                          {{265, 64, 15, 21}, {281, 64, 15, 21}, 249, 79},
                          {{297, 64, 15, 21}, {58, 65, 15, 21}, 249, 79},
                          {{42, 36, 15, 22}, {110, 57, 15, 22}, 249, 79}};
constexpr Pose kJellyfish[] = {{{242, 66, 19, 6}, {242, 73, 19, 6}, 40, 109}};
constexpr Pose kCastle[] = {{{130, 0, 44, 32}, {175, 0, 44, 32}, 86, 116},
                            {{220, 0, 44, 32}, {265, 0, 44, 32}, 86, 116},
                            {{130, 33, 44, 32}, {175, 33, 44, 32}, 86, 116}};
constexpr Pose kFern[] = {{{265, 33, 25, 30}, {291, 33, 25, 30}, 143, 117},
                          {{58, 34, 25, 30}, {84, 34, 25, 30}, 143, 117}};
constexpr Look kLooks[] = {
    // in the order of kFindRows
    {kLighthouse, {{40, 0, 17, 35}, 280, 33}, {{0, 0, 0, 0}, 0, 0}, 0xffefbd, 0xc8977d},
    {kKite, {{106, 0, 23, 33}, 185, 31}, {{0, 0, 0, 0}, 0, 0}, 0xcead94, 0xddc3be},
    {kSailboat, {{145, 66, 18, 13}, 62, 75}, {{0, 0, 0, 0}, 0, 0}, 0xe1beb5, 0xe19b79},
    {kTurtle, {{216, 78, 25, 11}, 64, 115}, {{26, 81, 25, 4}, 61, 126}, 0x949969, 0x455635},
    {kBuoy, {{74, 65, 15, 21}, 249, 79}, {{0, 0, 0, 0}, 0, 0}, 0xad483f, 0xd98969},
    {kJellyfish, {{242, 80, 19, 6}, 40, 109}, {{0, 0, 0, 0}, 0, 0}, 0x71b6b5, 0xd6f3e6},
    {kCastle, {{220, 33, 44, 32}, 86, 116}, {{90, 80, 34, 10}, 90, 148}, 0xa6764e, 0xc89368},
    {kFern, {{0, 36, 25, 30}, 143, 117}, {{164, 79, 36, 11}, 145, 147}, 0x6e2c15, 0x9a3f1c},
};
enum { LIGHTHOUSE, KITE, SAILBOAT, TURTLE, BUOY, JELLYFISH, SANDCASTLE, FERN };
constexpr uint8_t kBackToFront[kFindsAPlace] = {LIGHTHOUSE, SAILBOAT, JELLYFISH, BUOY, TURTLE, KITE, SANDCASTLE, FERN};

Seen seen(const Thing& a) {
    const Look& l = a.look();
    const float t = a.t;
    Seen s = a.s;
    bool back = false;
    switch (a.i) {
        case SAILBOAT: s.off = {wanders(t * 2.2f, 180.0f, back), nearest(1.6f * sinf(t * 1.1f))}; break;
        case TURTLE: {
            constexpr uint8_t kSteps[] = {0, 1, 2, 1};
            s.pose = l.poses[kSteps[(int)(t * 1.4f) & 3]];
            s.off.x = wanders(t * 1.5f, 300.0f, back);
            break;
        }
        // five poses, upright the middle one
        case BUOY:
            s.pose = l.poses[2 + nearest(2.0f * sinf(t * 1.4f))];
            s.off.y = nearest(1.5f * sinf(t * 1.4f + 1.0f));
            break;
        case KITE: s.off = {nearest(15.0f * sinf(t * 0.8f)), nearest(7.8f * sinf(t * 1.3f + 1.0f))}; break;
        case SANDCASTLE: s.pose = l.poses[1 + nearest(sinf(t * 3.0f))]; break;
        case FERN: s.pose = l.poses[sinf(t * 5.0f) > 0.2f]; break;
        default: break;
    }
    if (back) s.flip = Canvas::kMirror;
    return s;
}

// Out over the sea to one side, then the other.
void beam(Canvas& cv, float t, float g) {
    // the lamp: its column in art pixels, its row on the screen; art pixels a part of the beam
    constexpr int kLampX = 292, kLampY = 118, kPart = 5;
    const float q = sinf(t * 0.6f), full = fabsf(q), reach = 20.0f + 70.0f * full;
    for (int u = 3; (float)u < reach; u += kPart) {
        const int x = (q > 0.0f ? kLampX - u - kPart : kLampX + u) * kPx, half = 3 + u * kPx / 20,
                  a = nearest((1.0f - (float)u / reach) * 0.34f * full * g * 255.0f);
        cv.fill(x, kLampY - half, kPart * kPx, 2 * half, kBeam, a / 2);
        cv.fill(x, kLampY - half + 2, kPart * kPx, 2 * half - 4, kBeam, a / 2);
    }
}

// The kite's string, down to its stake, and the bows of its tail; `flat`: as a shape that is not there yet.
void kiteLine(Canvas& cv, Spot off, float t, uint32_t flat, int alpha) {
    constexpr int kKnots = 26, kStakeX = 162 * kPx, kStakeY = 131 * kPx, kFromX = 196 * kPx, kFromY = 63 * kPx,
                  kBows = 5;
    const int x0 = kFromX + off.x, y0 = kFromY + off.y;
    for (int i = 1; i <= kKnots; ++i) {
        const float u = (float)i / (float)kKnots;
        cv.fill(x0 + nearest((float)(kStakeX - x0) * u),
                y0 + nearest((float)(kStakeY - y0) * u + 39.0f * sinf(kPi * u) * (1.0f - 0.3f * u)), kPx, kPx,
                flat ? flat : kString, alpha);
    }
    for (int k = 0; k < kBows; ++k)
        cv.fill(x0 + 6 + nearest(1.8f * (float)(k + 1) * sinf(t * 2.6f - 0.9f * (float)k) + 4.8f * (float)k),
                y0 + 9 + k * 12, 4 * kPx, 2 * kPx,
                flat        ? flat
                    : k & 1 ? kPaleBow
                            : kRed,
                alpha);
}

struct Jelly {
    float x, y;
    int size;
};   // the middle of each, in art pixels; how big, of 256
constexpr Jelly kJellies[] = {{56, 112, 256}, {34, 107, 205}, {80, 105, 154}};

void jellies(const Thing& a, bool found) {
    const Look& l = a.look();
    const Figure &ink = l.poses[0].ink, &flat = l.poses[0].flat;
    float k = 0.0f;
    for (const Jelly& j : kJellies) {
        const float q = found ? 0.5f + 0.5f * sinf(a.t * 1.5f + k * 2.1f) : 0.5f,
                    x = j.x + (found ? 2.0f * sinf(a.t * 0.4f + k) : 0.0f);
        const int size = nearest((float)j.size * (0.85f + 0.15f * q)), w = (ink.w * size >> 8) * kPx,
                  h = (ink.h * size >> 8) * kPx, px = nearest(x * kPx) - w / 2, py = nearest(j.y * kPx) - h / 2;
        const auto bare = [&](int dx, int dy, uint32_t c, int alpha) {
            a.cv.figure(px + dx, py + dy, flat.w, flat.h, a.sheet, flat.x, flat.y, c, c, 0, alpha, 0, 0, size);
        };
        k += 1.0f;
        if (!found) {
            bare(0, 0, a.picked ? kFindHalo : a.in.unfound, a.picked ? kPickedLineA : a.in.unfoundA);
            continue;
        }
        glow(a.cv, x, j.y, (float)size * 0.07f, (float)size * 0.024f, kGlow, (0.5f + 0.35f * q) * a.g);
        if (a.picked)
            for (const int d : {-kPx, kPx}) {
                bare(d, 0, kFindHalo, 255);
                bare(0, d, kFindHalo, 255);
            }
        a.cv.figure(px, py, ink.w, ink.h, a.sheet, ink.x, ink.y, l.own, l.ownLit, 0, nearest(255.0f * a.g), 0, 0, size);
    }
}

void gone(const Thing& a) {
    if (a.i == JELLYFISH) {
        jellies(a, false);
        return;
    }
    if (a.i == KITE)
        kiteLine(a.cv, {0, 0}, 0.0f, a.picked ? kFindHalo : a.in.unfound, a.picked ? kPickedLineA : a.in.unfoundA);
    missing(a, a.i == BUOY ? 1 << 2 : a.i == SANDCASTLE ? 1 << 1 : 1);   // the pose its outline was made from
}

void around(const Thing& a) {
    Canvas& cv = a.cv;
    const Seen& s = a.s;
    if (a.i == LIGHTHOUSE) {
        beam(cv, a.t, a.g);
        glow(cv, 292.0f, 39.0f, 7.0f, 6.0f, 0xffe0a0, 0.6f * a.g);
    }
    shadow(a);
    if (a.i == TURTLE)
        for (int k = 1; k <= 4; ++k) {
            const int x = s.pose.x * kPx + s.off.x + (s.flip ? s.pose.ink.w * kPx + k * 15 : -k * 15);
            if (x > (s.pose.x - 12) * kPx)
                cv.fill(x, (126 + (k & 1)) * kPx, 2 * kPx, kPx, kTrack, nearest(255.0f * a.g));
        }
    if (a.i != SAILBOAT && a.i != BUOY) return;
    const Figure& f = s.pose.ink;
    // the water shows it shorter than it stands; the row it floats at
    const int rows = f.h * 5 / 8, foot = a.i == SAILBOAT ? 88 : 99;
    cv.figure(s.pose.x * kPx + s.off.x, foot * kPx, f.w, rows, a.sheet, f.x, f.y + f.h - rows, a.look().own,
              a.look().ownLit, s.flip | Canvas::kUpset, nearest(kMirroredA * a.g), kPx, (int)(a.t * 11.0f) & 63);
}

void there(const Thing& a) {
    if (a.i == JELLYFISH) {
        jellies(a, true);
        return;
    }
    if (a.i == KITE) kiteLine(a.cv, a.s.off, a.t, 0, nearest(255.0f * a.g));
    stands(a);
}

}   // namespace

const FindScene kFindsBeach = {core::unit::FindsBeach,
                               kLooks,
                               kBackToFront,
                               0x382848,
                               0x5c4450,
                               66,
                               87,
                               seen,
                               gone,
                               around,
                               there,
                               {{24, 88, 7}, {140, 85, 8}, {160, 98, 9}, {215, 90, 7}, {88, 102, 7}}};

}   // namespace gfx::page
