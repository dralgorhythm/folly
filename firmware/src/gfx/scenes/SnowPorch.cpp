// METAL's scene: chimes hung from the beam of a porch in the snow, between two lanterns. Up is high and down is low, for all of it.
//   SET       what hangs: six rods (808), two bells (COWBELL), six discs (PLATE)
//   TUNE      how high the lowest of them ends, SPREAD how far above and beside it the others do
//   WAVE      the weight under each: a block for the square, a point for the triangle
//   RING      the cord that ties them together, a ball on it: the slacker, the more they strike each other
//   NOISE     the snow in the air
//   VEL BRIGHT the weights, from a dull one struck softly to a white one struck hard; and how white a hit turns them goes by how hard it was
//   HPF       the mist lying on the snow: what is under it is not heard
//   LO, HI    the left and the right lantern. FREQ how high it hangs, RES how narrow its halo, DECAY the tassel under it, LEVEL its size
// A hit runs along the chimes as a swing, each hit on top of the last, and lights each lantern, which dims over its own DECAY; a knob's turn stirs the
// chimes too. Another SET is let down from the beam while the last goes up into it. The hare crosses the snow now and then, Milo bats at the tassel over him, and Tiny sleeps. The place and its figures:
// tools/art/snow_porch.py.
#include "engines/Metal.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace mt = engines::metal;

constexpr int kBeam = 78, kFloor = 435;                    // the beam's under side and the porch floor, as tools/art/snow_porch.py paints them
constexpr int kPitchLo = 390, kPitchHi = 176, kPitchMax = 1350, kOctave = 120;   // y of the lowest pitch and of the highest; pitch in tenths of a semitone
constexpr int kMiddle = 480, kLanternX[] = {174, 786};
constexpr uint32_t kSnow = 0xf2f8f8, kCord = 0xc8b49a, kDark = 0x1a1a22, kWood = 0x7c5040, kSteel = 0x9aa8b4, kMist = 0xb8ccda;
constexpr int kFlakes = 30, kSwing = 20, kHareX = 640, kHareY = 432;
constexpr Figure kLantern = {4, 2, 29, 34}, kBell = {38, 4, 28, 28}, kGong = {72, 6, 28, 28}, kFlake[] = {{107, 5, 11, 11}, {123, 6, 7, 7}}, kHare = {6, 47, 27, 31}, kHareRuns = {40, 52, 40, 23};
constexpr Figure kMilo[] = {{5, 91, 22, 29}, {37, 91, 22, 29}, {69, 91, 26, 29}}, kTiny = {102, 93, 27, 20};

float yOf(float pitch) { return (float)kPitchLo - pitch * (float)(kPitchLo - kPitchHi) / (float)kPitchMax; }

// The sets as they hang: how far above the lowest each one is, in octaves (the engine's ratios), out of order so that the tall and short mix.
struct Hung { uint8_t n; float octave[6]; };   // count-ok: the most any set hangs
constexpr Hung kHung[] = {
    {6, {0.568f, 1.395f, 0.0f, 1.962f, 0.848f, 1.348f}},
    {2, {0.0f, 0.567f}},
    {6, {0.672f, 1.408f, 0.0f, 1.545f, 1.095f, 1.199f}},
};
static_assert(sizeof kHung / sizeof kHung[0] == mt::kPlate + 1, "a set that hangs per Set");

// One of them hung at `x0` with its low end at y, leaning: `sway` px to the side down there. The weight below it says the WAVE. `grown`: how much of
// it is there, 0..1. `weigh`: only the weight, which hangs nearer than the mist.
void chime(Canvas& cv, const Backdrop& cast, int set, float grown, int x0, int y, int sway, bool point, uint32_t c, uint32_t lit, uint32_t weight, bool weigh) {
    const uint32_t shade = mix(c, kDark, 140);
    const int size = nearest(256.0f * grown);
    if (size < 24) return;   // (gone into the beam)
    const int body = y - (84 * size >> 8), top = set == mt::k808 || body < kBeam ? kBeam + 18 * size / 256 : body, wx = x0 + sway * 5 / 4;
    auto xAt = [&](int yy) { return x0 + sway * (yy - kBeam) / (y - kBeam > 1 ? y - kBeam : 1); };
    constexpr int kPieces = 4;
    if (!weigh) for (int k = 0; k < kPieces; ++k) {   // the cord in four pieces, leaning with the swing
        const int a = kBeam + (top - kBeam) * k / kPieces, b = kBeam + (top - kBeam) * (k + 1) / kPieces;
        cv.fill(xAt(a), a, kPx, b - a, kCord);
    }
    if (!weigh && set == mt::k808) {
        const int half = 3 + 9 * size / 256;
        for (int k = 0; k < 2 * kPieces; ++k) {   // a rod in eight, each a little further over
            const int a = top + (y - top) * k / (2 * kPieces), n = top + (y - top) * (k + 1) / (2 * kPieces) - a, x = xAt(a);
            cv.fill(x - half, a, 2 * half, n, c);
            if (half < 12) continue;   // (too thin for its light)
            cv.fill(x - 9, a, 2 * kPx, n, lit);
            cv.fill(x + 6, a, 2 * kPx, n, shade);
        }
        cv.fill(xAt(top) - half, top + 6, 2 * half, kPx, shade);
        cv.fill(xAt(y) - half, y - kPx, 2 * half, kPx, shade);
    } else if (!weigh) {
        const Figure& f = set == mt::kCowbell ? kBell : kGong;
        cv.figure(xAt(y) - (f.w * size >> 8) * kPx / 2, y - (f.h * size >> 8) * kPx, f.w, f.h, cast, f.x, f.y, c, lit, 0, 255, 0, 0, size);
    }
    if (!weigh) return;
    cv.fill((xAt(y) + wx) / 2 - 1, y, kPx, 12, kCord);
    const int heavy = 6 * size / 256;
    // the weight is a piece of wood with the lanterns' light on its left and top; it whitens as it is struck
    const uint32_t bright = mix(weight, kCord, 130), dim = mix(weight, kDark, 150);
    constexpr int kRows = 4;   // count-ok: a point in four steps, a block as high
    for (int k = 0; k < kRows; ++k) {
        const int half = (point ? kRows - k : 3) * heavy, high = point ? kPx * (heavy / 2) : heavy, top2 = y + 12 + high * k;
        if (half < kPx || high < kPx) return;
        cv.fill(wx - half, top2, 2 * half, high, k || point ? weight : bright);
        cv.fill(wx - half, top2, 2 * kPx, high, bright);
        cv.fill(wx + half - 2 * kPx, top2, 2 * kPx, high, dim);
    }
}

// A lantern hung with its light at y; `glow`, how much of its hit is left.
void lantern(Canvas& cv, const Backdrop& cast, int x, float pitch, const int16_t* band, float glow, float spring, uint32_t lane) {
    const float level = (float)band[mt::LO_LEVEL - mt::LO_FREQ] * 0.001f, res = (float)band[mt::LO_RES - mt::LO_FREQ] * 0.001f;
    const float decay = (float)band[mt::LO_DECAY - mt::LO_FREQ];
    const int y = nearest(yOf(pitch));
    const int size = nearest(150.0f + 130.0f * level + 24.0f * spring), ri = nearest(12.6f * (float)(kPx * size) / 256.0f);
    const float lit = floorf(glow * (0.4f + 0.6f * level) * 8.0f + 0.7f) * 0.125f;   // in eighths: it is sent again only at a step
    const uint32_t shine = mix(lane, kSnow, 170), paper = mix(mix(kSnow, lane, 120), mix(lane, kDark, nearest(110.0f + 90.0f * level)), nearest(190.0f * lit)), light = mix(kSnow, shine, nearest(190.0f * lit));   // lit is bright, whatever the lane's colour
    cv.fill(x - 1, kBeam, kPx, y - ri - 9 - kBeam, kCord);
    // its halo in the cold air: tall for a wide band, a thin line for a narrow one
    const float wide = 46.0f + 36.0f * level, tall = 100.0f - 90.0f * res;
    for (int k = 0; k < 3; ++k) {   // count-ok: three rounds inside each other, each of them in bars (whole rows are quick to lay)
        const float part = 1.0f - 0.27f * (float)k, bar = tall * part * 0.125f;
        constexpr int kBars = 8;
        for (int b = -kBars; b < kBars; ++b) {
            const float u = ((float)b + 0.5f) * 0.125f;
            const int half = nearest(wide * part * sqrtf(1.0f - u * u)), y0 = y + nearest(bar * (float)b);
            cv.fill(x - half, y0, 2 * half, y + nearest(bar * (float)(b + 1)) - y0, shine, 22 + nearest(38.0f * lit));
        }
    }
    // and on what stands round it: the snow under it, and the inner edge of the post beside it
    const int seen = 70 + nearest(110.0f * level);
    round(cv, x, kFloor - 15, 1.6f * wide, 15.0f, shine, seen);
    cv.fill(x < kMiddle ? 42 : kWidth - 48, y - 63, 2 * kPx, 126, shine, seen);
    cv.figure(x - (kLantern.w * size >> 8) * kPx / 2, y - (18 * size >> 8) * kPx, kLantern.w, kLantern.h, cast, kLantern.x, kLantern.y, paper, light, 0, 255, 0, 0, size);
    // the tassel, a longer one hanging further round
    const int len = 4 + nearest(9.0f * root4(decay)), lean = nearest(18.0f * sinf(3.0f * turns(decay)));
    cv.fill(x - 3, y + ri + 12, 2 * kPx, len, lane);
    cv.fill(x - 7 + lean, y + ri + 12 + len, 15, 15, shine);
    cv.fill(lean < 0 ? x + lean : x, y + ri + 12 + len, lean < 0 ? -lean + 1 : lean + 1, kPx, lane);
}

}  // namespace

void snowPorch(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Turn turn{in.turnMs, in.turnWay};
    const int16_t* v = in.v;
    const Moves& m = in.moves;
    const int16_t* bands[] = {v + mt::LO_FREQ, v + mt::HI_FREQ};
    float glow[2];   // count-ok: LO and HI
    for (int k = 0; k < 2; ++k) glow[k] = ringing(m, 130.0f, 90.0f + 0.3f * (float)bands[k][mt::LO_DECAY - mt::LO_FREQ]);   // count-ok: LO and HI
    // the chimes: the hit swings their weights out, and they settle in the time real ones would
    const float spread = (float)v[mt::SPREAD] * 0.002f, part = in.swap.part(mt::SET);
    auto across = [&](int set) { const int n = kHung[set].n; return ((n == 2 ? 150.0f : 57.0f) + 18.0f * spread) * (float)(n - 1); };   // from the first to the last
    const int was = part < 1.0f ? in.swap.was : v[mt::SET];
    const float wide = between(across(was), across(v[mt::SET]), part), x0 = (float)kMiddle - wide * 0.5f;
    const uint32_t c = mix(lane, kSteel, 165), hot = mix(lane, kSnow, 200);
    const float velBright = (float)v[mt::VEL_BRIGHT] * 0.001f, struck = ringing(m, 100.0f, 220.0f) * (1.0f - velBright * (1.0f - m.force));
    const uint32_t weight = mix(hot, kWood, nearest(255.0f * struck));
    auto sway = [&](int i) {   // the hit runs along them, and they settle in the time real ones would
        const float all = (float)kSwing * shaken(m, 1900.0f, 0.0085f, 45.0f * (float)i) + 22.0f * turn.spring() * cosf(0.8f * (float)i);
        return all > 40.0f ? 40.0f : all < -40.0f ? -40.0f : all;
    };
    const auto weightOf = [&](int i, int n) {   // the left ones as a soft hit sounds, the right ones as a hard one
        const float u = 2.0f * (float)i / (float)(n - 1) - 1.0f;
        return mix(u < 0.0f ? kDark : kSnow, weight, velBright > 0.0f ? nearest((30.0f + 225.0f * velBright) * fabsf(u)) : 0);
    };
    auto hang = [&](int set, float down, bool weigh) {   // let `down` from the beam, 0..1
        const Hung& h = kHung[set];
        for (int i = 0; i < h.n; ++i) {
            const int hx = nearest(x0 + wide * (float)i / (float)(h.n - 1));
            const int y = nearest(between((float)(kBeam + 30), yOf((float)v[mt::TUNE] + h.octave[i] * spread * (float)kOctave), down));
            chime(cv, *in.cast, set, down, hx, y, nearest(sway(i) * (float)(y - kBeam) / 300.0f), v[mt::WAVE] == mt::kTriangle, c, hot, weightOf(i, h.n), weigh);
        }
    };
    const auto all = [&](bool weigh) {
        if (part < 1.0f) hang(was, 1.0f - part, weigh);
        hang(v[mt::SET], part, weigh);
    };
    all(false);
    // the cord through them
    {
        const int n = nearest(wide) + 1;
        const float sag = (float)v[mt::RING] * 0.108f;
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < n; ++i) {
            const float u = 2.0f * (float)(i / kPx * kPx) / (float)n - 1.0f;
            ys[i] = (int16_t)(kBeam + 24 + nearest(sag * (1.0f - u * u)));
        }
        cv.curve(nearest(x0), ys, n, 2 * kPx, kCord);
        round(cv, kMiddle, kBeam + 27 + nearest(sag), 13.0f, 13.0f, hot);
    }
    // the hare: over the snow in a few bounds, and at some later hit back again
    {
        constexpr uint32_t kRunMs = 1500;
        const bool runs = m.slow.ms < kRunMs, away = m.slow.n & 1;   // where it is, or is on its way to
        const float part = runs ? (float)m.slow.ms / (float)kRunMs : 1.0f, gone = away ? strides(part) : 1.0f - strides(part);
        const Figure& f = runs ? kHareRuns : kHare;
        const int up = nearest(24.0f * fabsf(runs ? sinf(4.0f * kPi * part) : turn.spring()));
        cv.figure(kHareX - nearest((m.slow.n ? gone : 0.0f) * 330.0f), kHareY - f.h * 2 * kPx * 3 / 8 - up, f.w, f.h, *in.cast, f.x, f.y, lane, hot, away == runs ? 0 : Canvas::kMirror, 255, 0, 0, 192);
    }
    // the mist from post to post, two banks of it
    if (v[mt::HPF] > 0) {
        constexpr int kX = 48, kW = 864, kBanks = 2;
        const float top = (float)(kFloor - kPitchHi) * (float)v[mt::HPF] / (float)kPitchMax;   // wisps along the floor from the first click
        int16_t* const ys = gColumns.a;
        for (int b = 0; b < kBanks; ++b) {
            for (int i = 0; i < kW; ++i) {
                const float x = (float)(i / kPx * kPx);
                const int y = kFloor - nearest(top * (1.0f - 0.12f * (float)b)) + nearest(5.0f * sinf(x * 0.017f + 2.0f * (float)b) + 5.0f * sinf(x * 0.0071f + 1.0f + (float)b));
                ys[i] = (int16_t)(y < kFloor ? y : kFloor);
            }
            cv.curve(kX, ys, kW, 0, kMist, kFloor, kMist, 70);
        }
    }
    all(true);
    for (int k = 0; k < 2; ++k) lantern(cv, *in.cast, kLanternX[k], (float)bands[k][0], bands[k], glow[k], turn.spring(), lane);   // count-ok: LO and HI
    // the cats: Milo has his eye on the tassel, and has a go at it with some of the hits
    const Figure& milo = kMilo[m.slow.n % 3 == 1 && m.slow.ms % 700u < 350u && m.slow.ms < 2100u ? 2 : swaying(m.runMs, 4700) > 0.4f];
    cv.figure(66, kFloor + 3 - milo.h * kPx, milo.w, milo.h, *in.cast, milo.x, milo.y, lane, hot);
    cv.figure(834, kFloor + 3 - kTiny.h * kPx, kTiny.w, kTiny.h, *in.cast, kTiny.x, kTiny.y, lane, hot, Canvas::kMirror);
    // the snow, coming down as slowly as snow does
    if (v[mt::NOISE] > 0) {
        for (int k = 0; k < kFlakes; ++k) {
            const int grown = ((v[mt::NOISE] * 60 + 999) / 1000 + (k * 7 + 3) % kFlakes) / kFlakes;   // more of them, then larger
            const float fine = (float)((v[mt::NOISE] + k * 1000 / kFlakes) % 1000) * 0.001f;   // and every click drifts them
            if (grown == 0) continue;
            const Figure& f = kFlake[grown > 1 && k % 3 == 0 ? 0 : 1];
            const uint32_t at = (uint32_t)(k + 1) * 2654435761u, takes = 9000u + (at >> 8) % 4000u, own = (m.runMs + (at >> 16) % takes) % takes;
            const float down = (float)own / (float)takes;
            const int x = 75 + (int)((at >> 16) % 810u) + nearest(18.0f * sinf(9.0f * down + (float)k) + 12.0f * fine), y = 96 + nearest(318.0f * down + 12.0f * fine);
            cv.figure(x, y, f.w, f.h, *in.cast, f.x, f.y, lane, hot, 0, nearest(235.0f * (down < 0.05f ? 20.0f * down : down > 0.92f ? 12.5f * (1.0f - down) : 1.0f)), 0, 0, grown > 1 ? 256 : 172);
        }
    }
}

}  // namespace scenes
}  // namespace gfx
