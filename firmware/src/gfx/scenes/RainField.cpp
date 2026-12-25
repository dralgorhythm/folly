// GRAIN's scene: a cloud over a field before the harvest. The wheat is the sample, from its start at the left to its end; what rains is grains of it.
//   SAMPLE    the wheat: how loud the sample is along its length
//   POSITION  where the cloud hangs, SPRAY how much of the field it reaches (the wheat in the lane's colour)
//   SCAN      the windsock: which way the grains are read, and how fast
//   SIZE      how long the drops are, DENSITY how many of them there are and how thick
//   REVERSE   the pool under it, from which that share of the drops rises
//   GAIN      how heavy the cloud is: large and low, or small and high
//   TUNE      how high it hangs, DETUNE how ragged its rain is
//   SHIMMER   the stars that are out, WIDTH how far the two small clouds stand off
//   ATTACK, DECAY, SUSTAIN, RELEASE   the far hills, read from the left, a crow over each corner, the further round with the longer time
// Two things move: the wind, that goes over the wheat from left to right in slow gusts and bows it as it passes, and the rain. A hit lights the wheat
// it rains on. The crows glide, Fern watches them, and a knob's turn sends a gust of its own. The place and its figures: tools/art/rain_field.py.
#include "engines/Grain.h"
#include "gfx/SampleWave.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Envelope.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace g = engines::grain;

// Where tools/art/rain_field.py paints the soil, the horizon and the windsock's pole, in page pixels.
constexpr int kSoil = 405, kFar = 300, kPoleX = 831, kPoleY = 150;
constexpr int kLeft = 80, kBar = 5, kFieldW = kSampleBars * kBar, kTall = 112;
constexpr Figure kCloud = {5, 4, 104, 43}, kDrop = {113, 4, 6, 12}, kCrows[] = {{141, 3, 23, 15}, {171, 9, 23, 15}, {111, 27, 25, 10}}, kSits[] = {{197, 61, 26, 29}, {229, 60, 25, 30}, {261, 60, 25, 30}}, kSockRing = {204, 4, 10, 13}, kStarFig = {256, 4, 13, 13};
constexpr int kCrowBody[] = {11, 5, 7}, kSockStep = 12;   // the row of a crow's body, wings up, down and spread; from one ring of the windsock to the next
constexpr uint32_t kLit = 0xfff6e6, kWheat = 0x9a7c3c, kHill = 0x5c5478, kHillShade = 0x443f64, kCrest = 0xc89a94, kPale = 0xdcdce4, kStorm = 0x3a3c50, kDusk = 0xb8a8bc, kAfterglow = 0xf0b48c, kWater = 0x7aa0c0;
constexpr int kDrops = 14, kStars = 20;
constexpr int kClump = 15, kClumps = kFieldW / kClump, kStalks = 44, kLeans = 7, kLeanStep = 26, kRoot = 9;   // px from one clump of wheat to the next; its window on the sheet, and the column it is rooted at

uint32_t scatter(uint32_t i) {   // the same every time it is drawn
    uint32_t r = (i + 1u) * 2654435761u;
    r ^= r >> 15;
    return r * 2246822519u >> 8;
}

void cloud(Canvas& cv, const Backdrop& cast, int x, int y, int size, uint32_t c, uint32_t lit, int flip = 0) {
    cv.figure(x - (kCloud.w * size >> 8) * kPx / 2, y - (kCloud.h * size >> 8) * kPx / 2, kCloud.w, kCloud.h, cast, kCloud.x, kCloud.y, c, lit, flip, 255, 0, 0, size);
}

}  // namespace

void rainField(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const Turn turn{in.turnMs, in.turnWay};
    const int16_t* v = in.v;
    const Envelope env{v[g::ATTACK], v[g::DECAY], v[g::SUSTAIN], v[g::RELEASE]};
    const uint32_t ms = in.moves.runMs;
    const float hit = floorf(5.0f * ringing(in.moves, 90.0f, 420.0f) + 0.5f) * 0.2f;   // (much of the field takes this light: in fifths)
    const uint32_t hot = mix(lane, kLit, 190);
    // the hills, and a crow for each time: a glide in a slow round, and now and then a few strokes to keep it up
    const EnvelopeLine hills(env, 66, kFar - 111, kFar, 16.5f, 66);   // (with every time at its longest it ends before the tree)
    hills.draw(cv, kCrest, kHill, kHillShade);
    for (int k = 0; k < 3; ++k) {   // count-ok: a bird for each time
        const uint32_t own = ms + 2300u * (uint32_t)k;
        const float round_ = 4.0f * turns(hills.ms[k]) + 0.9f * swaying(ms, 9000, 2.0f * (float)k);
        const int x = hills.x[k == 2 ? 4 : k + 1] + nearest(24.0f * cosf(round_)), y = hills.y[k == 2 ? 4 : k + 1] - 45 + nearest(15.0f * sinf(round_));
        const int beat = own % 6900u < 1040u ? (int)(own % 6900u / 130u) & 1 : 2;
        cv.figure(x - 34, y - kCrowBody[beat] * kPx, kCrows[beat].w, kCrows[beat].h, cast, kCrows[beat].x, kCrows[beat].y, lane, hot, k == 1 ? Canvas::kMirror : 0);
    }
    // the windsock
    {
        const float pull = (float)v[g::SCAN] * 0.055f;   // px, the way it blows
        const float len = fabsf(pull), droop = 24.0f - len * 0.4f;
        for (int k = 3; k >= 0; --k) {   // count-ok: the sock in four rings, hanging when there is no wind (its reach rounds up at SCAN's very end: the last click is one thousandth)
            const int out = nearest(len * 0.32885f * (float)k), x = pull < 0.0f ? kPoleX - out - kSockRing.w * kPx : kPoleX + out, y = kPoleY + nearest(droop * (float)k + (float)(2 * k) * sinf((float)v[g::SCAN] * 0.06f) + 1.6f * (float)k * swaying(ms, 2100, -0.8f * (float)k) * len / 55.0f);
            cv.figure(x, y, kSockRing.w, kSockRing.h, cast, kSockRing.x + k * kSockStep, kSockRing.y, lane, hot, pull < 0.0f ? Canvas::kMirror : 0);
        }
    }
    const int x = kLeft + nearest((float)v[g::POSITION] * 0.001f * (float)(kFieldW - 1)), reach = v[g::SPRAY] * kFieldW / 2000 + kBar;
    // the rain
    const float gain = (float)v[g::GAIN] / 240.0f, half = 78.0f + (float)v[g::SPRAY] * 0.12f + 36.0f * gain, puff = 21.0f + 15.0f * gain;
    const int y = 214 - v[g::TUNE] * 62 / 240 + nearest(14.0f * turn.spring() + 60.0f * gain), base = y + nearest(puff * 0.6f);
    const int wide = nearest(half * 0.8f);
    const float ragged = (float)v[g::DETUNE] * 0.09f, length = 6.0f + 5.0f * root4((float)v[g::SIZE]) + (float)v[g::SIZE] * 0.08f;
    const float pond = 6.0f + (float)v[g::REVERSE] * 0.13f;   // half of the pool that REVERSE's drops leap up out of, close together, as a spring does
    for (int i = 0; i < kDrops; ++i) {   // each comes out of the cloud, falls at its own pace into the wheat (or rises from the pool), and has a new place the next time
        const int thick = (v[g::DENSITY] / 8 + i * 5 % kDrops + 8) / kDrops;   // each click thickens one of them
        if (thick == 0) continue;
        const uint32_t takes = 1150u + 90u * (uint32_t)(i % 5), own = ms + (uint32_t)i * 477u;
        const uint32_t r = scatter((uint32_t)i + 16u * (own / takes));
        const bool back = (int)((r >> 10) % 1000u) < v[g::REVERSE];
        const float p = (float)(own % takes) / (float)takes, down = back ? 1.0f - p : p;
        const int len = nearest(length * (0.85f + 0.05f * (float)(i % 5))), at = x + nearest(((float)((i * 9 + 4) % kDrops) + 0.5f - 0.5f * (float)kDrops) * 2.0f * (back ? pond : (float)wide) / (float)kDrops + ragged * ((float)(r % 100u) * 0.01f - 0.5f) + 4.0f * sinf((float)v[g::SIZE] * 0.17f + 1.6f * (float)i));
        const int top = base + nearest(down * (float)((back ? kSoil + 15 : kSoil - 24) - len - base)), size = 110 + 22 * thick + (int)(length * 0.6f), dh = (kDrop.h * size >> 8) * kPx, dw = (kDrop.w * size >> 8) * kPx;
        const uint32_t c = back ? kWater : mix(lane, kPale, 170);
        const int seen = nearest(255.0f * (p < 0.12f ? p / 0.12f : p > 0.9f ? (1.0f - p) * 10.0f : 1.0f));
        if (len > dh) cv.fill(at - kPx / 2, back ? top + dh / 2 : top, kPx, len - dh / 2, mix(c, kPale, 190), seen);   // the streak of a long one
        cv.figure(at - dw / 2, back ? top : top + len - dh, kDrop.w, kDrop.h, cast, kDrop.x, kDrop.y, c, kLit, back ? Canvas::kUpset : 0, seen, 0, 0, size);
    }
    // the wheat, each clump as tall as the sample is loud there, bowed by the gust that is passing over it
    if (const int8_t* wave = sampleWave(in.samples, v[g::SAMPLE])) {
        const uint32_t ripe = mix(lane, kLit, 235 - nearest(110.0f * hit));
        for (int i = 0; i < kClumps; ++i) {
            const int cx = kLeft + i * kClump + kClump / 2;
            int loud = 0;
            for (int k = 0; k < kClump / kBar; ++k) loud = wave[i * kClump / kBar + k] > loud ? wave[i * kClump / kBar + k] : loud;
            const float gust = 0.5f + 0.5f * swaying(ms, 5600, -0.0085f * (float)cx) + 0.22f * swaying(ms, 2300, -0.023f * (float)cx);
            const int lean = nearest(0.6f + 3.6f * gust + 2.4f * turn.spring() * cosf(0.01f * (float)(cx - x)));
            const int h = 8 + loud * (kStalks - 8) / 127 - (int)(scatter((uint32_t)i) % 3u), k = lean < 0 ? 0 : lean < kLeans ? lean : kLeans - 1;
            const int over = cx - x < 0 ? x - cx : cx - x, edge = reach - over + kClump / 2;   // px of it that are in the cloud's reach: a clump takes its colour as the reach comes over it
            const uint32_t c = edge <= 0 ? kWheat : mix(ripe, kWheat, edge < kClump ? 255 * edge / kClump : 255);
            cv.figure(cx - kRoot * kPx, kSoil - h * kPx, kLeanStep - 2, h, cast, 6 + kLeanStep * k, 58, c, mix(c, kLit, 130));
        }
    }
    if (v[g::REVERSE] > 0) {   // the pool in front, that share of the drops comes up from
        round(cv, x, kSoil + 15, pond, 5.0f + pond * 0.05f, kWater);
        round(cv, x - nearest(pond * 0.2f), kSoil + 13, pond * 0.5f, 3.0f, mix(kWater, kLit, 130));
    }
    // the stars, neighbours never level with each other, and the clouds over it all
    for (int i = 0; i < kStars; ++i) {
        const int grown = ((v[g::SHIMMER] + 7) / 8 + i) / kStars;   // each click grows one of them
        if (grown == 0) continue;
        const int sx = 213 + i * 29, sy = 78 + i * 2 % 5 * 14 + (int)(scatter((uint32_t)i) % 22u), size = 112 + grown * 32 + nearest(48.0f * ringing(in.moves, 60.0f, 300.0f, (float)(i * 37 % 200)));   // (they glitter after a hit)
        cv.figure(sx - (kStarFig.w * size >> 8) * kPx / 2, sy - (kStarFig.h * size >> 8) * kPx / 2, kStarFig.w, kStarFig.h, cast, kStarFig.x, kStarFig.y, lane, kLit, 0, 255, 0, 0, size);
    }
    // the clouds have the evening's colour, and the sun that has gone down still lights them from below: the heavier, the less
    const uint32_t c = mix(kStorm, mix(lane, kDusk, 60), nearest(30.0f + 150.0f * gain)), lit = mix(c, kAfterglow, nearest(80.0f + 120.0f * gain));
    const int off = nearest(half + 45.0f + (float)v[g::WIDTH] * 0.19f + 10.0f * turn.spring());
    for (int s = -1; s <= 1; s += 2) cloud(cv, cast, x + s * (off + nearest(61.0f * gain + 0.5f)), y + 15, 92, mix(c, kDusk, 130), kAfterglow, s < 0 ? 0 : Canvas::kMirror);   // count-ok: one to each side
    cloud(cv, cast, x, y - 6, nearest((96.0f + (float)v[g::SPRAY] * 0.1f) * (0.88f + 0.4f * gain)), c, lit);
    // Fern, by the pole: she looks up at the crows for a while, and then back over the field
    const Moves::Act& act = in.moves.slow;
    const Figure& fern = turn.live() || (act.n % 3 == 1 && act.ms < 2200u) ? kSits[1 + ((turn.live() ? in.turnMs : act.ms) / 160u & 1u)] : kSits[0];
    cv.figure(864 - fern.w * kPx / 2, 429 - fern.h * kPx, fern.w, fern.h, cast, fern.x, fern.y, lane, kLit, Canvas::kMirror);
}

}  // namespace scenes
}  // namespace gfx
