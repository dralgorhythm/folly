// The effects a send slot can hold, as places (N7): on the desk, in SETUP and on the slot's own row, something that
// stands in a landscape. What is measured is the same: time runs from left to right, the left side is over the line and the right side under it,
// and what is sounding lights.
//   DELAY    a shore at night. The lighthouse is the hit, the echoes stand along the water, and the water's mirror is the right side.
//            MODEL is what they are: DIGITAL and PINGPONG poplars, TAPE telegraph poles (AGE leans them), LORES tower blocks (CRUSH their
//            storeys), REVERSE sails that swell toward the echo (SWELL), PITCH balloons, each higher or lower than the last by INTERVAL
//   REVERB   a town over still water, its skyline the tail: a few buildings large enough to know, thinning out into bars. HALL is an arcade,
//            ROOM houses, PLATE a sheet hung in a frame, SPRING one coiled wire, CLOUD clouds with stars going up out of them (SHIMMER)
//   CHORUS   under the sea. The surface is the dry sound; the two copies are two shoals, as deep as they are late. TONE is how far the daylight
//            reaches, HPF how high the sand lies
#include "fx/FxModels.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

namespace gfx::page {
namespace {

using scenes::nearest;
using scenes::round;

constexpr int kPad = 20;
constexpr uint32_t kLamp = 0xffe9b0, kStone = 0xd8d4cc, kBrick = 0xb4533e;

float real(int view, const int16_t* v, int i) { return (float)fxReal(fxDef(view, i), v[i]); }

struct Sky { uint32_t band[4], water[3]; };   // count-ok: from the top down to the line, and from the line down
// A sky over its water, the line between them at `mid`.
void ground(Canvas& cv, Box b, int mid, const Sky& s) {
    const int up = mid - b.y, down = b.y + b.h - mid;
    auto band = [&](int y0, int y1, uint32_t c) {   // its first rows are broken up into the one above
        cv.fill(b.x, y0, b.w, y1 - y0, c);
        cv.fill(b.x, y0 - 6, b.w, scenes::kPx, c);
    };
    cv.fill(b.x, b.y, b.w, up / 4, s.band[0], 255, 6);
    for (int i = 1; i < 4; ++i) band(b.y + up * i / 4, b.y + up * (i + 1) / 4, s.band[i]);   // count-ok: the sky's four
    for (int i = 0; i < 3; ++i) cv.fill(b.x, mid + down * i / 3, b.w, down * (i + 1) / 3 - down * i / 3, s.water[i], 255, i == 2 ? 6 : 0);   // count-ok: the water's three
    for (int i = 1; i < 3; ++i) cv.fill(b.x, mid + down * i / 3 + 3, b.w, scenes::kPx, s.water[i - 1]);   // count-ok: and their two edges
}

// The hit at the left end of the line, and its reflection: a tower whose lamp burns while the hit is new.
void tower(Canvas& cv, int x, int mid, int tall, bool lit) {
    for (int side = 0; side < 2; ++side) {   // count-ok: the tower and its reflection
        for (int d = 0; d < tall - 18; d += 18) {
            const int half = 9 - 4 * d / tall, n = d + 18 > tall - 18 ? tall - 18 - d : 18;
            const uint32_t c = d / 18 & 1 ? kBrick : kStone;
            cv.fill(x - half, side ? mid + 2 + d : mid - d - n, 2 * half, side ? n - 3 : n, side ? mix(c, 0x1a2434, 110) : c);
        }
        const int y = side ? mid + 2 + tall - 18 : mid - tall;
        cv.fill(x - 8, y, 16, 15, side ? 0x2a3040 : 0x20242e);
        cv.fill(x - 5, y + 3, 10, 9, lit ? kWhite : mix(kLamp, 0x20242e, side ? 90 : 200));
    }
    if (lit) round(cv, x, mid - tall + 7, 15.0f, 15.0f, kLamp);
}

// The delay's models, by their rows in fx/FxModels.h
enum DelayModel { DIGITAL, PINGPONG, TAPE, LORES, REVERSE, PITCH };
static_assert(PITCH == fx::kDelayModelCount - 1, "a kind of thing on the shore for each delay model");
enum ReverbModel { HALL, PLATE, ROOM, SPRING, CLOUD };
static_assert(CLOUD == fx::kReverbModelCount - 1, "a kind of skyline for each reverb model");

struct Echo {
    int x, h, w;      // where it stands, how tall it is, how wide at most
    int n;            // the first is 1
    float bend;       // MOD, px
    float character;  // 0..1
    bool below;       // the right side: under the line, on the water
    uint32_t c;
};

void echo(Canvas& cv, int model, const Echo& e, int mid, int tall) {
    auto slab = [&](int d, int n, int x0, int w, uint32_t c) {   // from d px off the line, n long; the water breaks it up
        if (n > 0 && w > 0) cv.fill(x0, e.below ? mid + 2 + d : mid - d - n, w, e.below && n > 4 ? n - 2 : n, c);
    };
    auto bent = [&](float d) { return nearest(e.bend * sinf(d * 0.05f + (float)e.n)); };
    if (model == REVERSE) {   // a sail: nothing, then more and more until the echo
        const int wide = (2 * e.w + 6) / 3 * 3;
        for (int i = 0; i < wide; i += 3) slab(0, nearest((float)e.h * powf((float)(i + 3) / (float)wide, 0.25f + 2.5f * e.character)), e.x - wide + i + bent((float)(i * 6)), 3, e.c);
        slab(0, e.h, e.x + bent((float)(wide * 6)), 2, kStone);
        return;
    }
    if (model == PITCH) {
        const int stop = nearest(e.character * (float)(fx::kPitchStopCount - 1));
        static constexpr int8_t kSemis[fx::kPitchStopCount] = {-12, -7, -5, 0, 5, 7, 12};   // fx::kPitchStopNames
        const int up = clampi(tall / 2 + e.n * kSemis[stop] * 2, 21, tall - 18), dx = bent((float)up);
        const float r = 3.0f + 15.0f * (float)e.h / (float)tall, thin = 0.4f + 0.6f * (float)e.w / 16.0f;
        slab(0, up, e.x, 1, mix(kStone, 0x2a3040, 120));
        round(cv, e.x + dx, e.below ? mid + 2 + up : mid - up, r * thin, r, e.c);
        return;
    }
    const int piece = model == LORES ? 6 + nearest(24.0f * e.character) : 6;
    for (int d = 0; d < e.h; d += piece) {
        const int n = e.h - d < piece ? e.h - d : piece;
        const float u = ((float)d + 0.5f * (float)n) / (float)e.h;
        int half = e.w / 2, dx = bent((float)d);
        if (model == TAPE) {
            half = u > 0.78f && u < 0.88f ? e.w : 2;
            dx += nearest(e.character * 24.0f * u * ((e.n & 1) ? 1.0f : -0.6f));
        } else if (model != LORES) {
            half = d == 0 ? 2 : 1 + nearest((float)e.w * 0.7f * sinf(scenes::kPi * (0.25f + 0.75f * u)));   // a poplar on its trunk: widest low down, a point at the top
            if (model == DIGITAL && e.character > 0.02f) cv.fill(e.x + dx - half - nearest(12.0f * e.character), e.below ? mid + 2 + d : mid - d - n, 2 * (half + nearest(12.0f * e.character)), n, e.c, 60);   // SMEAR
        }
        slab(d, n, e.x + dx - half, 2 * half, e.c);
        if (model == LORES && n > 5) slab(d + n / 3, 3, e.x + dx - half + 3, half > 4 ? 4 : 2, kLamp);
    }
}

void delayShore(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v, Box b, uint32_t acc) {
    constexpr int kMostEchoes = 48, kWide = 16;
    constexpr uint32_t kFar = 0x3c5468;
    const int bpm = bpmOf(ui.project(), ui.pattern()), model = clampi(v[kFxModel], 0, fx::kDelayModelCount - 1), mid = b.y + b.h / 2, tall = b.h / 2 - 12;
    ground(cv, b, mid, {{0x141c30, 0x1c2a42, 0x284058, 0x3c5a6c}, {0x2a4456, 0x203448, 0x182638}});
    const float ms = (float)delayMs(v[0], v[1], bpm), beat = 60000.0f / (float)bpm, window = beat * cap::kStepsPerBar / cap::kStepsPerBeat;
    const float fb = real(FX_DELAY, v, 2) / 100.0f, dark = 1.0f - v[3] / 127.0f, early = 0.25f * real(FX_DELAY, v, 4) / 100.0f, thin = v[6] / 127.0f;
    const int x0 = b.x + kPad + kWide, pw = b.w - 2 * kPad - 2 * kWide;
    for (int k = 1; k < cap::kStepsPerBar / cap::kStepsPerBeat; ++k) {   // a buoy a beat
        const int x = x0 + jr(pw * k * beat / window);
        cv.fill(x - 2, mid - 6, 5, 9, kBrick);
        cv.fill(x - 2, mid + 6, 5, 3, 0x584454);
    }
    float lvl = real(FX_DELAY, v, 7) / 100.0f;
    int wireX = x0, wireY = mid - tall * 5 / 6;
    for (int k = 1; k <= kMostEchoes; ++k, lvl *= fb) {
        const int h = jr(tall * lvl);
        if (h < 3) break;
        const float age = (float)(k - 1) / (float)k;   // 0 for the first echo, toward 1
        const uint32_t c = mix(kFar, acc, jr(170 * dark * (0.3f + 0.7f * age)));
        for (int side = 1; side >= 0; --side) {   // count-ok: the right side on the water, the left on the shore
            if (model == PINGPONG && (k & 1) == side) continue;
            const float at = ms * (float)k * (side ? 1.0f - early : 1.0f);
            if (at > window) continue;
            const bool lit = sounding(f, at, 130.0f);
            const Echo e{x0 + jr(pw * at / window), h, kWide - jr((kWide - 5) * thin * (0.4f + 0.6f * age)), k, 9.0f * v[5] / 127.0f, (float)v[kFxCharacter] / 127.0f, side == 1, lit ? kWhite : side ? mix(c, 0x203448, 175) : c};
            echo(cv, model, e, mid, tall);
            if (model == TAPE && !side) {   // the wire from pole to pole
                const int y = mid - h * 5 / 6;
                for (int i = 1; i < 8; ++i) cv.fill(wireX + (e.x - wireX) * i / 8, wireY + (y - wireY) * i / 8 + nearest(9.0f * sinf(scenes::kPi * (float)i / 8.0f)), scenes::kPx, 2, 0x8ea0b0);   // count-ok: in eighths
                wireX = e.x;
                wireY = y;
            }
        }
    }
    cv.fill(b.x, mid, b.w, 2, 0x5c7a88);
    tower(cv, b.x + kPad + kWide / 2, mid, tall, sounding(f, 0.0f, 130.0f));
}

// ---- DELAY on its own row, full bleed (tools/art/delay_lake.py): a lake at dusk that hands every hit back. The lighthouse is the hit. Its stone skips
// away over the water, and wherever it comes down an echo stands: TIME is how far apart, FEEDBACK how many, RETURN how high the first stands out of the
// water. What the water mirrors is the right side: SPREAD pulls it out of line, and PINGPONG gives every other echo to it alone. TONE lets the far ones
// fade into the dusk, MOD sets water and trees swaying, HPF is the mist that takes their feet. A turn makes them all bob.
constexpr Figure kPoplar = {8, 4, 13, 62}, kFir = {28, 4, 17, 62}, kPole = {50, 4, 18, 62}, kTower = {76, 1, 13, 65}, kSail = {94, 3, 26, 63}, kLight = {190, 1, 38, 65}, kStoneFig = {236, 4, 4, 2};
constexpr Figure kBalloon[] = {{178, 4, 7, 10}, {164, 4, 11, 15}, {146, 4, 15, 20}, {124, 4, 19, 25}};
constexpr Figure kEchoes[] = {kPoplar, kFir, kPole, kTower, kSail};
void delayLake(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v, uint32_t acc, const Backdrop& cast) {
    constexpr int kLine = 288, kLightX = 346, kFrom = 378, kWide = 560, kMost = 32, kPx = scenes::kPx;
    constexpr float kLitMs = 160.0f;
    constexpr uint32_t kMist = 0x8c7898, kDusk = 0x3c4468;
    const int bpm = bpmOf(ui.project(), ui.pattern()), model = clampi(v[kFxModel], 0, fx::kDelayModelCount - 1);
    const float ms = (float)delayMs(v[0], v[1], bpm), beat = 60000.0f / (float)bpm, window = beat * cap::kStepsPerBar / cap::kStepsPerBeat;
    const float fb = real(FX_DELAY, v, 2) / 100.0f, dark = 1.0f - v[3] / 127.0f, early = 0.25f * real(FX_DELAY, v, 4) / 100.0f, back = real(FX_DELAY, v, 7) / 100.0f, own = (float)v[kFxCharacter] / 127.0f;
    const scenes::Turn turn{f.turnMs, f.turnWay};
    const int bends = model == TAPE ? nearest(9.0f * own) : 0, swing = nearest(15.0f * v[5] / 127.0f), sway = (int)(f.tp.playing ? f.hitAgeMs / 60 : 0) & 31;
    auto xAt = [&](float at) { return kFrom + nearest((float)kWide * at / window); };
    float level[kMost + 1];
    int n = 0;
    for (float l = back; n < kMost && l * 186.0f >= 5.0f && ms * (float)(n + 1) <= window; l *= fb) level[++n] = l;
    for (int k = 1; k < cap::kStepsPerBar / cap::kStepsPerBeat; ++k) {   // a buoy a beat
        const int x = xAt((float)k * beat);
        cv.fill(x - 3, kLine + 3, 6, 6, kBrick);
        cv.fill(x - 3, kLine + 12, 6, kPx, 0x6c4458);
    }
    const uint32_t up = mix(acc, kWhite, 120);
    for (int k = n; k >= 1; --k) {   // the near ones stand before the far
        const float age = (float)(k - 1) / (float)k;
        const int fog = 255 - nearest(225.0f * dark * (0.2f + 0.8f * age));
        for (int side = 1; side >= 0; --side) {   // count-ok: the right side in the water, the left over it
            if (model == PINGPONG && (k & 1) == side) continue;
            const float at = ms * (float)k * (side ? 1.0f - early : 1.0f), since = f.tp.playing ? (float)f.hitAgeMs - at : -1.0f;
            const bool lit = since >= 0.0f && since < kLitMs;
            const float leap = (lit ? 15.0f * (1.0f - since / kLitMs) : 0.0f) + 14.0f * turn.spring() * (k & 1 ? 1.0f : -0.6f);
            const int x = xAt(at);
            const uint32_t c = lit ? mix(kWhite, acc, 150) : side ? mix(acc, kDusk, 190) : acc, l = lit ? kWhite : side ? mix(up, kDusk, 170) : up;
            const int flip = side ? Canvas::kUpset : 0, alpha = side ? fog * 190 / 255 : fog, moves = bends + (side ? swing : swing / 4);
            if (model == PITCH) {
                static constexpr int8_t kSemis[fx::kPitchStopCount] = {-12, -7, -5, 0, 5, 7, 12};   // fx::kPitchStopNames
                const Figure& b = kBalloon[clampi((int)(level[k] * 4.0f), 0, 3)];
                const int high = clampi(96 + k * kSemis[nearest(own * (float)(fx::kPitchStopCount - 1))] * 2, b.h * kPx, 200) + nearest(leap);
                cv.fill(x, side ? kLine : kLine - high + b.h * kPx, 1, high - b.h * kPx, side ? mix(kStone, kDusk, 90) : kStone);
                cv.figure(x - b.w * kPx / 2, side ? kLine + (high - b.h * kPx) * 3 / 4 : kLine - high, b.w, b.h, cast, b.x, b.y, c, l, flip, alpha, moves, sway + k);
                continue;
            }
            const Figure& e = kEchoes[model < TAPE + 2 ? model : (int)TAPE + 2];
            const int h = clampi(nearest(level[k] * 186.0f + leap), 3, e.h * kPx), rows = side ? h * 3 / 4 / kPx + 1 : (h + 2) / kPx, x0 = x - e.w * kPx / 2;
            if (model == LORES && own > 0.02f) {   // CRUSH: its floors come apart
                const int floor_ = 9 - nearest(5.0f * own);
                for (int r = 0; r < rows; r += floor_) {
                    const int m = rows - r < floor_ ? rows - r : floor_, off = nearest(24.0f * own * (float)((r * 5 + k * 3) % 7 - 3) / 3.0f);
                    cv.figure(x0 + off, side ? kLine + (rows - r - m) * kPx : kLine - h + r * kPx, e.w, m, cast, e.x, e.y + r, c, l, flip, alpha, moves, sway + k);
                }
                continue;
            }
            const int y = side ? kLine : kLine - h;
            if (own > 0.02f && model != TAPE && model != PINGPONG)   // SMEAR, SWELL: what it drags along
                for (int g = model == DIGITAL ? 1 : 2; g; --g) cv.figure(x0 - nearest((float)g * 27.0f * own), y, e.w, rows, cast, e.x, e.y, c, l, flip, alpha / (1 + g), moves, sway + k);
            cv.figure(x0, y, e.w, rows, cast, e.x, e.y, c, l, flip, alpha, moves, sway + k);
            if (model == TAPE && !side && k < n) {   // the wire on to the next
                const int x1 = xAt(ms * (float)(k + 1)), y1 = kLine - nearest(level[k + 1] * 186.0f), gap = x1 - x;
                for (int i = 1; i < 12; ++i) cv.fill(x + gap * i / 12, y + 6 + (y1 - y) * i / 12 + nearest(12.0f * sinf(scenes::kPi * (float)i / 12.0f)), gap / 24 + 1, 2, 0xb8b0c4, fog);   // count-ok: in twelfths
            }
            if (lit && !side) for (int r = 0; r < 2; ++r) {   // count-ok: the stone's two rings
                const int wide = nearest(20.0f + 0.35f * since) + r * 24;
                cv.fill(x - wide, kLine + 3 + r * 9, 2 * wide, kPx, r ? up : kWhite, 220 - r * 70);
            }
        }
    }
    const int mist = nearest(108.0f * v[6] / 127.0f);
    for (int i = 0; i < 3 && mist > 0; ++i) cv.fill(0, kLine - mist * (3 - i) / 3, kWidth, mist * (3 - i) / 3 + 3 * i, kMist, 80);   // count-ok: three layers of it
    // the lighthouse, and the stone on its way
    const bool hit = f.tp.playing && (float)f.hitAgeMs < kLitMs;
    cv.figure(kLightX - 57, kLine + 3, kLight.w, kLight.h * 3 / 4, cast, kLight.x, kLight.y + kLight.h / 4, acc, up, Canvas::kUpset, 110, 3 + swing / 2, sway);
    cv.figure(kLightX - 57, kLine + 6 - kLight.h * kPx, kLight.w, kLight.h, cast, kLight.x, kLight.y, acc, up);
    if (hit) for (int i = 0; i < 12; ++i) cv.fill(kLightX + 15 + i * 51, 116 - i * 3, 51, 9 + i * 6, kLamp, 150 - i * 11);   // count-ok: its beam, wider and fainter
    if (hit) round(cv, kLightX, 120, 24.0f, 24.0f, kLamp);
    if (f.tp.playing && n && (float)f.hitAgeMs < ms * (float)n) {
        const float u = (float)f.hitAgeMs / ms, way = u - floorf(u);
        const int k = (int)u, x = k ? xAt((float)f.hitAgeMs) : kLightX + nearest((float)(xAt(ms) - kLightX) * way), top = 24 + nearest(110.0f * level[k + 1]);
        const int y = kLine - nearest(4.0f * way * (1.0f - way) * (float)top);
        cv.figure(x - 6, y - 6, kStoneFig.w, kStoneFig.h, cast, kStoneFig.x, kStoneFig.y, acc, up);
        cv.fill(x - 18, y - 3 + (way < 0.5f ? 4 : -4), 6, kPx, kStone, 150);
        cv.fill(x - 5, kLine + 9, 9, kPx, kStone, 120);
    }
}

void reverbTown(Canvas& cv, const UiFrameState& f, const int16_t* v, Box b, uint32_t acc) {
    constexpr int kPitch = 9, kBuildings = 3;
    constexpr float kLongest = 12.0f, kFillMs = 260.0f;   // DECAY's longest, and how long the largest SIZE takes to fill in
    constexpr uint32_t kFar = 0x40405e;
    const int model = clampi(v[kFxModel], 0, fx::kReverbModelCount - 1), mid = b.y + b.h / 2, tall = b.h / 2 - 8;
    ground(cv, b, mid, {{0x18152c, 0x231e3e, 0x342b52, 0x4e3e64}, {0x352c4c, 0x272240, 0x1c1930}});
    const float size = real(FX_REVERB, v, 0) / 100.0f, dec = real(FX_REVERB, v, 1), late = real(FX_REVERB, v, 3) * 0.001f, damp = 1.0f - v[2] / 127.0f, back = real(FX_REVERB, v, 7) / 100.0f;
    const float own = (float)v[kFxCharacter] / 127.0f;
    const bool frozen = v[1] == fxMax(fxDef(FX_REVERB, 1));
    const int gap = jr(b.h * 0.1f * v[4] / 127.0f), w = kPitch - 1 - jr(5 * v[6] / 127.0f), sway = jr(10 * v[5] / 127.0f);
    const int x0 = b.x + kPad + 12, n = (b.w - 2 * kPad - 20) / kPitch;
    if (gap > 0) {   // WIDTH: the quay the town stands on, and the strand across from it
        cv.fill(b.x, mid - gap, b.w, gap, 0x2c2540);
        cv.fill(b.x, mid - gap, b.w, scenes::kPx, 0x7a6a8c);
        cv.fill(b.x, mid + 2, b.w, gap, 0x211c34);
        cv.fill(b.x, mid + gap, b.w, 2, 0x4c4264);
    }
    auto after = [&](int i) { const float a = (float)i / (float)n; return a * a * kLongest - late; };   // short tails get room: the square of the way across
    auto level = [&](int i) { const float t = after(i); return t < 0.0f || (!frozen && t >= dec) ? 0.0f : (1.0f - (frozen ? 0.0f : t / dec)) * back; };
    auto tone = [&](int i, int side) {
        const uint32_t dry = mix(kFar, acc, jr(200 * damp * (frozen ? 0.0f : after(i) / dec)));
        return side ? mix(dry, 0x272240, 175) : dry;
    };
    auto rings = [&](int i, int to) {
        const float t = after(i) * 1000.0f, spans = after(to) * 1000.0f - t;
        return sounding(f, t, spans > 120.0f ? spans : 120.0f);
    };
    int first = 0;
    while (first < n && after(first) < 0.0f) ++first;   // PRE-DLY
    const int unit = 4 + jr(3.0f * size), room = tall - gap - sway;   // SIZE: how wide its first buildings are, in columns of the tail
    const int thin = first + (model == CLOUD || model == SPRING ? 0 : kBuildings * unit);   // and from here on it is bars
    for (int side = 0; side < 2; ++side) {   // count-ok: left over the line, right under it
        auto slab = [&](int at, int d, int len, int x, int ww, uint32_t c) { if (len > 0 && ww > 0) cv.fill(x, side ? at + gap + 2 + d : at - gap - d - len, ww, len, c); };
        const uint32_t lamp = side ? 0x8a6c50 : kLamp;
        for (int k = 0; k < kBuildings && thin > first; ++k) {
            const int i = first + k * unit, x = x0 + i * kPitch, wide = unit * kPitch - 4, h = jr((float)room * level(i + unit / 2)), at = mid + jr(sway * sinf((float)i * 0.55f));
            if (h < 6) break;
            const bool lit = rings(i, i + unit);
            const uint32_t c = tone(i, side), shade = mix(c, 0x1c1930, 150), glow = lit ? kWhite : lamp;   // what sounds has its lights up
            if (model == HALL) {   // an arch, deeper in its wall the more DIFFUSE there is, and the light behind it
                const float open = 0.86f - 0.36f * own;
                for (int dx = 0; dx < wide; dx += 3) {
                    const float u = ((float)dx + 1.5f - 0.5f * (float)wide) / (0.36f * (float)wide);
                    const int up = u * u >= 1.0f ? 0 : nearest((float)h * open * (0.5f + 0.5f * sqrtf(1.0f - u * u)));
                    slab(at, 0, up * 2 / 3, x + dx, 3, mix(glow, side ? 0x272240 : 0x4e3e64, lit ? 230 : 130));
                    slab(at, up, h - up, x + dx, 3, c);
                }
                slab(at, h, 4, x - 2, wide + 4, shade);
            } else if (model == ROOM) {   // a house; EARLY is how tall the near ones stand
                const int body = jr((float)h * (0.3f + 0.35f * own)), roof = jr((float)h * 0.3f), pane = wide / 5;
                slab(at, 0, body, x + 3, wide - 6, c);
                for (int d = 0; d < roof; d += 3) { const int in = d * (wide / 2 - 3) / roof; slab(at, body + d, 3, x + in, wide - 2 * in, shade); }
                slab(at, body + roof / 3, roof, x + wide * 3 / 4, 6, shade);
                slab(at, body / 3, body / 3, x + 3 + pane / 2, pane, glow);
                slab(at, body / 3, body / 3, x + wide - 3 - pane * 3 / 2, pane, k == 1 && !lit ? shade : glow);
            } else {   // PLATE: a sheet hung in its frame, as long at each place as the tail is strong there
                const int top = jr((float)room * level(first)) - 9;
                if (k == 0) {
                    slab(at, 0, top + 9, x - 6, 5, kStone);
                    slab(at, 0, top + 9, x + kBuildings * unit * kPitch - 4, 5, kStone);
                    slab(at, top + 5, 5, x - 6, kBuildings * unit * kPitch + 7, kStone);
                }
                for (int j = 0; j < unit; ++j) {
                    const int len = jr((float)top * 0.9f * level(i + j) / (back > 0.0f ? back : 1.0f));
                    slab(at, top - len, len, x + j * kPitch + 2, kPitch, (k * unit + j) % (3 + jr(9.0f * (1.0f - own))) == 1 ? (lit ? kWhite : mix(c, kWhite, 150)) : c);   // DIFFUSION: how close its ripples are
                }
            }
        }
        if (model == SPRING) {   // one wire, wound closer by TENSION
            int16_t* const ys = gColumns.a;
            int len = 0;
            const float turn = 0.14f + 0.36f * own;
            for (; len < (n - first) * kPitch && level(first + len / kPitch) > 0.0f; ++len) {
                const float here = level(first + len / kPitch), then = level(first + len / kPitch + 1), h = (float)room * (here + (then - here) * (float)(len % kPitch) / (float)kPitch);
                const int up = nearest(h * (0.5f + 0.5f * cosf((float)len * turn))), at = mid + jr(sway * sinf((float)len * 0.06f));
                ys[len] = (int16_t)(side ? at + gap + 2 + up : at - gap - up);
            }
            const int thick = 5 - 3 * v[6] / 127, x = x0 + first * kPitch;
            if (len > 1) cv.curve(x, ys, len, thick, tone(first, side));
            for (int i = first; i < first + len / kPitch; ++i)   // what sounds of it
                if (rings(i, i + 1)) cv.curve(x + (i - first) * kPitch, ys + (i - first) * kPitch, kPitch, thick + 1, kWhite);
            continue;
        }
        for (int i = thin; i < n; ++i) {
            const uint32_t rnd = ((uint32_t)i * 2654435761u) >> 7;
            if (size > 0.0f && after(i) * 1000.0f < kFillMs * size * (float)(rnd & 0xff) / 255.0f && i % 3) continue;   // count-ok: every third is an early reflection
            const int rough = 70 + (int)((rnd >> (side * 9)) & 0x1f), h = jr((float)room * level(i) * (float)rough / 101.0f), at = mid + jr(sway * sinf((float)i * 0.55f)), x = x0 + i * kPitch;
            if (h < 2) continue;
            const uint32_t c = rings(i, i + 1) ? kWhite : tone(i, side);
            if (model != CLOUD) {
                slab(at, 0, h, x, w, c);
                if (model == ROOM && (rnd >> 18 & 3u) == 0 && h > 15) slab(at, h / 2, 4, x + 2, 4, lamp);   // count-ok: a window in four
                continue;
            }
            if (i % 2) continue;   // count-ok: a puff over two
            const float r = 5.0f + 0.16f * (float)h;
            round(cv, x, side ? at + gap + 2 + h * 2 / 3 : at - gap - h * 2 / 3, r + 3.0f * (float)w / (float)kPitch, r, c);
            const int up = h * 2 / 3 + (int)r + nearest(own * (12.0f + 1.6f * (float)i));   // its star
            if (own > 0.02f && !side && gap + up < tall) cv.fill(x, at - gap - up, 3, 3, kLamp);
        }
    }
    cv.fill(b.x, mid, b.w, 2, 0x6a5a80);
    tower(cv, b.x + kPad, mid, tall, sounding(f, 0.0f, 130.0f));
}

void chorusSea(Canvas& cv, const UiFrameState& f, const int16_t* v, Box b, uint32_t acc) {
    constexpr float kTurn = 2.0f * scenes::kPi, kShownSec = 2.0f, kLatestMs = 45.0f;
    const int dry = b.y + 36, pw = b.w - 2 * kPad, foot = b.y + b.h, room = foot - dry - 18;
    const float depth = real(FX_CHORUS, v, 1) / 100.0f, late = real(FX_CHORUS, v, 2), fb = real(FX_CHORUS, v, 3) / 100.0f, apart = kTurn / 2.0f * real(FX_CHORUS, v, 4) / 100.0f, back = real(FX_CHORUS, v, 7) / 100.0f;
    // the sky, the water with the daylight in it, the sand
    cv.fill(b.x, b.y, b.w, dry - b.y, 0x8fb0b4, 255, 6);
    cv.fill(b.x, dry - 9, b.w, 9, 0xb8ccc0);
    constexpr int kDepths = 8;
    const int light = v[5] * (kDepths * 32) / 127;   // TONE
    for (int i = 0; i < kDepths; ++i) {
        const int here = clampi(light - i * 24, 0, 255), y0 = dry + (foot - dry) * i / kDepths, y1 = dry + (foot - dry) * (i + 1) / kDepths;
        cv.fill(b.x, y0, b.w, y1 - y0, mix(mix(0x2f7a86, 0x1c4a60, 255 - i * 30), mix(0x173a50, 0x0c1c30, 255 - i * 30), here), 255, i == kDepths - 1 ? 6 : 0);
    }
    const int sand = 6 + v[6] * 60 / 127;   // HPF
    for (int i = 0; i < 6; ++i) {   // count-ok: dunes in six
        const int x = b.x + b.w * i / 6, w = b.w / 6;
        cv.fill(x, foot - sand + (i * 5 % 4) * 3, w, sand - (i * 5 % 4) * 3, i & 1 ? 0x6e6450 : 0x7c705a, 255, 3);
    }
    const uint32_t tones[2] = {acc, kInk};   // count-ok: left, right
    const uint32_t sea = 0x1a4458;
    auto deep = [&](float x, int side, int again) {   // how deep a copy swims, x of the way across
        const float ms = late + late * 0.45f * depth * sinf(kTurn * real(FX_CHORUS, v, 0) * kShownSec * x + (side ? apart : 0.0f));
        return dry + jr((float)room * ms * (again ? 1.35f : 1.0f) / kLatestMs);
    };
    int16_t* const ys = gColumns.a;
    for (int again = fb > 0.02f ? 1 : 0; again >= 0; --again)   // FEEDBACK: the copies once more, fainter and later
        for (int side = 1; side >= 0; --side) {   // count-ok: left, right
            const uint32_t c = mix(tones[side], sea, jr(255 * back * (again ? fb : 1.0f)));
            for (int i = 0; i < pw; ++i) ys[i] = (int16_t)deep((float)i / (float)pw, side, again);
            cv.curve(b.x + kPad, ys, pw, 2, mix(c, sea, 110));
            constexpr int kFish = 15;
            for (int k = 0; k < kFish; ++k) {   // the shoal along its way
                const int i = (2 * k + 1 + side) * pw / (2 * kFish + 2), x = b.x + kPad + i, y = ys[i], big = again ? 3 : 5;
                cv.fill(x - 2 * big, y - big / 2, 3 * big, big + 1, c);
                cv.fill(x - big, y - big / 2 - 2, big, big + 5, c);
                cv.fill(x - 3 * big, y - big / 2 - 1, big - 1, big + 3, c);
            }
        }
    if (f.tp.playing && (float)f.hitAgeMs < kShownSec * 1000.0f) {   // the hit goes across with them
        const float x = (float)f.hitAgeMs / (kShownSec * 1000.0f);
        for (int side = 0; side < 2; ++side) round(cv, b.x + kPad + nearest(x * (float)pw), deep(x, side, 0), 8.0f, 6.0f, kWhite);   // count-ok: left, right
    }
    // the surface, and a boat on it
    cv.fill(b.x, dry - 1, b.w, 3, kInk);
    const int bx = b.x + b.w - 84;
    cv.fill(bx, dry - 9, 42, 6, kBrick);
    cv.fill(bx + 6, dry - 3, 30, 3, kBrick);
    cv.fill(bx + 18, dry - 30, 3, 21, kStone);
    for (int i = 0; i < 5; ++i) cv.fill(bx + 23, dry - 27 + i * 3, 3 + i * 3, 3, kInk);   // count-ok: its sail
}

// ---- REVERB on its own row (tools/art/reverb_fjord.py): a fjord at night, in fog, and you in a boat on it. Later is farther off. A hit is the
// lantern: its ring goes out over the water, and shore after shore answers it, each later than the last, dimmer, and slower to go out, until the fog
// keeps the rest. DECAY is how many shores come out of the fog, SIZE how far apart they lie, PRE-DLY the open water before the first, WIDTH how far
// the two sides stand open, DAMP how cold and dull the far answers are, LOW CUT the fog lying on the water, MOD how it drifts, RETURN how bright
// the answers are. MODEL is what stands on the shores: a cathedral (DIFFUSE: more of them behind), a shipyard's steel (DIFFUSION), a village (EARLY:
// how large its near houses are), pylons and their wire (TENSION: how level it hangs), clouds that let stars go up (SHIMMER).
// The dog in the boat is half asleep: nothing here hurries.
constexpr Figure kShores[] = {{0, 0, 112, 36}, {0, 36, 112, 36}, {0, 72, 112, 36}, {0, 108, 112, 36}, {0, 144, 112, 34}}, kHomes[] = {{118, 104, 112, 36}, {118, 140, 112, 36}, {230, 104, 88, 36}, {230, 140, 88, 36}}, kBanks[] = {{118, 0, 200, 27}, {118, 30, 200, 27}}, kGlow = {118, 63, 61, 34};
constexpr uint32_t kDogCoat = 0xb85c2c;   // as DOG in tools/art/reverb_fjord.py
constexpr Figure kBoat = {190, 59, 60, 34}, kDog = {262, 71, 15, 15}, kDogLooks = {280, 66, 17, 10}, kDogFaces = {300, 66, 17, 10}, kDogTail[] = {{282, 86, 16, 7}, {300, 80, 10, 15}};
static_assert(sizeof kShores / sizeof kShores[0] == fx::kReverbModelCount, "a shore for each reverb model");
// How brightly a place `at` ms away still shines: it comes up slowly and sinks slower, and a new hit takes over from the last without a flash.
[[gnu::noinline]] float glimmer(const UiFrameState& f, bool frozen, float at, float rise, float fall) {
    float swell = 0.0f;
    for (int h = 0; h < UiFrameState::kPast && f.tp.playing; ++h) {
        const float since = (float)f.past[h] - at, here = since < 0.0f ? 0.0f : since < rise ? since / rise : frozen ? 1.0f : expf((rise - since) / fall);
        if (here > swell) swell = here;
    }
    return swell;
}
void reverbFjord(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, const Backdrop& cast) {
    constexpr int8_t kHomeOf[] = {1, -1, 3, 0, -1, 2, 1, 3};   // which homes stand on each shore, the nearest first; -1 the model's landmark
    constexpr int kFar = 258, kMiddle = 640, kLayers = 8, kPx = scenes::kPx, kWater = 156;   // y of the far end of the water, and how much nearer your feet are
    constexpr uint32_t kCold = 0x5468a0, kNight = 0x1c2444, kPale = 0xc4ccec, kFog = 0x7886b0, kFogTop = 0xa8b4d4;
    const int model = clampi(v[kFxModel], 0, fx::kReverbModelCount - 1);
    const float size = real(FX_REVERB, v, 0) / 100.0f, dec = real(FX_REVERB, v, 1) * 1000.0f, dull = 1.0f - v[2] / 127.0f, late = real(FX_REVERB, v, 3), back = real(FX_REVERB, v, 7) / 100.0f, own = (float)v[kFxCharacter] / 127.0f;
    const bool frozen = v[1] == fxMax(fxDef(FX_REVERB, 1));
    const scenes::Turn turn{f.turnMs, f.turnWay};
    const float age = f.tp.playing ? (float)f.hitAgeMs : -1.0f, time = (float)(f.runMs % 6000000u) * 0.001f;   // the fog and the boat go by the time sounded, so no hit ever sends them back
    auto near = [](float ms) { return 1.0f / (1.0f + 0.62f * log2f(1.0f + ms / 90.0f)); };   // how large a thing stands, as many ms away: 1 at your feet
    auto rowOf = [&](float n) { return kFar + nearest((float)kWater * n); };
    auto open = [&](float n) { return 12.0f + (70.0f + 390.0f * v[4] / 127.0f) * powf(n, 1.6f); };   // half the open water there
    const float mod = v[5] / 127.0f;
    // the round a light makes in fog: three over each other, brightest in the middle
    auto glow = [&](int x, int y, float size, float strong, uint32_t c) {
        for (int i = 3; i > 0; --i) {   // count-ok: the three
            const int gs = nearest(size * (0.34f + 0.22f * (float)i));
            cv.figure(x - (kGlow.w * gs >> 8) * kPx / 2, y - (kGlow.h * gs >> 8) * kPx / 2, kGlow.w, kGlow.h, cast, kGlow.x, kGlow.y, c, c, 0, nearest(strong * (float)(88 - 16 * i)), 0, 0, gs);
        }
    };
    for (int k = kLayers - 1; k >= 0; --k) {   // the far ones first
        const float at = 30.0f * exp2f((float)k) * (0.3f + 1.5f * size) + late;
        const float left = frozen ? 1.0f : 1.0f - at / dec, n = near(at);
        if (left <= 0.0f) continue;
        const float strong = left * (0.25f + 0.75f * back);
        const float swell = age < 0.0f ? 0.25f : glimmer(f, frozen, at, 320.0f, 600.0f + 0.5f * at);   // stopped, they only glimmer; below in eighths, so that a shore is sent again only at a step
        const float lit = floorf(8.0f * swell * (0.45f + 0.55f * strong) + 0.5f) / 8.0f;
        const Figure& g = model == CLOUD || kHomeOf[k] < 0 ? kShores[model] : kHomes[kHomeOf[k]];   // the model's landmark on one shore near and one far, homes on the others, each its own
        const int s = 6 * nearest((float)kShores[0].w / (float)g.w * 430.0f / 6.0f * n * (0.75f + 0.5f * size) * (model == ROOM && k < 4 ? 0.7f + 0.6f * own : 1.0f)), wide = (g.w * s >> 8) * kPx, high = (g.h * s >> 8) * kPx;
        const int y = rowOf(n), out = nearest(open(n)), seen = nearest(255.0f * (0.72f + 0.75f * n > 1.0f ? 1.0f : 0.72f + 0.75f * n) * (left < 0.2f ? left * 5.0f : 1.0f) * (0.3f + 0.7f * back));
        const float cold = dull * (0.35f + 0.65f * (1.0f - n));
        const uint32_t hue = mix(kCold, acc, nearest(235.0f * cold)), answer = mix(hue, kPale, 185), rim = mix(hue, kNight, 70 + nearest(185.0f * lit)), windows = mix(mix(kPale, kLamp, nearest(200.0f * cold)), kNight, 60 + nearest(195.0f * lit));
        const int lift = model == CLOUD ? nearest(60.0f * n) + 9 : 0, hang = model == SPRING ? nearest((float)(k & 1 ? 1 : -1) * 21.0f * (1.0f - own) * n) : 0;
        const int side = k & 1;   // from the right, then from the left, and so on into the dark
        const int edge = side ? kMiddle - out : kMiddle + out;
        const int x = side ? edge - wide : edge, top = y - high - lift - hang, flip = side ? 0 : Canvas::kMirror;
        if (lit > 0.1f) glow(x + wide * (side ? 3 : 2) / 5, y - high * 2 / 3 - lift, 560.0f * n + 60.0f, lit * (1.0f - 0.3f * n), answer);   // the fog round it takes the light
        if (own > 0.02f && model <= PLATE) for (int e = 2; e; --e) cv.figure(x + (side ? -1 : 1) * nearest((float)e * 42.0f * own * n), top - nearest((float)e * 15.0f * own * n), g.w, g.h, cast, g.x, g.y, rim, windows, flip, seen / (1 + e), 0, 0, s);   // count-ok: two more behind
        cv.figure(x, top, g.w, g.h, cast, g.x, g.y, rim, windows, flip, seen, 0, 0, s);
        if (model == CLOUD && own > 0.02f) for (int i = 0; i < 3; ++i) {   // count-ok: three stars a cloud
            const int up = nearest(own * (float)(45 + 36 * i) * (0.5f + n)), z = i ? kPx : 2 * kPx;
            if (top - up > 66) cv.fill(x + wide * (i + 1) / 4, top - up, z, z, windows, 230);
        }
        // the fog between this shore and the next: always some; LOW CUT raises it
        const Figure& b = kBanks[k & 1];
        const float cut = v[6] / 127.0f, mist = floorf(4.0f * lit + 0.5f) * 0.25f;   // (a bank is wide: it takes the light in fourths)
        const int from = nearest((3.0f + 42.0f * mod) * sinf(time * (0.08f + 0.2f * mod) + 1.9f * (float)k)), rise = nearest(66.0f * n * cut + 7.0f * turn.spring());
        for (int e = 1; e >= 0 && (k < 2 || k == 3 || k == 5); --e) {   // count-ok: the thin of it, then the thick, sliding past each other
            const int bs = 8 * nearest((36.0f * n + 11.0f) * (e ? 1.0f : 0.78f) * (0.8f + 0.5f * cut)), bw = (b.w * bs >> 8) * kPx, bh = (b.h * bs >> 8) * kPx;
            cv.figure(edge + (side ? -70 : 70) - bw / 2 + (e ? from : -from), y + nearest(21.0f * n) - bh - (e ? rise : rise / 2), b.w, b.h, cast, b.x, b.y, mix(answer, kFog, nearest(150.0f * mist * (0.4f + 0.6f * strong))), mix(answer, mix(kFogTop, kFog, 110), nearest(150.0f * mist)), side ? Canvas::kMirror : 0, e ? 70 + nearest(60.0f * cut) : 105 + nearest(85.0f * cut), 0, 0, bs);
        }
        if (lit > 0.1f) for (int i = 0; i < 9; ++i) {   // count-ok: its light comes over the water to you, nine glints
            const int w = nearest((float)wide * (0.42f - 0.035f * (float)i) * (i % 3 == 1 ? 0.55f : 1.0f)) / kPx * kPx, gx = x + wide * (side ? 3 : 2) / 5 - w / 2 + (i % 3 - 1) * nearest(15.0f * n) + (kMiddle - edge) * i / 60;
            cv.fill(gx, y + 2 * kPx + nearest((float)(i * 14) * n) / kPx * kPx, w, n > 0.45f ? 2 * kPx : kPx, i & 1 ? hue : windows, nearest(230.0f * lit) * (10 - i) / 12);
        }
    }
    // the rings on their way out: quick at your feet, slower and slower over the far water
    for (int h = 0; h < UiFrameState::kPast && age >= 0.0f; ++h) {
        const float out = (float)f.past[h];
        if (out > 8000.0f || (!frozen && out >= dec)) break;
        const float n = near(out), dim = frozen ? 1.0f : 1.0f - out / dec;
        const int half = nearest(open(n) + 60.0f * n), y = rowOf(n), alpha = nearest(190.0f * dim * (0.3f + 0.7f * n) * (out < 500.0f ? out / 500.0f : 1.0f));   // (it comes up on its way: the rush at your feet is not seen)
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < 2 * half; ++i) { const float u = ((float)i + 0.5f) / (float)half - 1.0f; ys[i] = (int16_t)(y + nearest(18.0f * n * (1.0f - u * u))); }
        cv.curve(kMiddle - half, ys, 2 * half, n > 0.4f ? 2 * kPx : kPx, mix(mix(acc, kPale, 130), kFog, alpha));
    }
    // you, your lantern and your dog
    const float flare = floorf(6.0f * glimmer(f, frozen, 0.0f, 280.0f, 900.0f) + 0.5f) / 6.0f;
    const int bx = 408, by = 333 + nearest(2.0f * sinf(time * 0.9f) + 3.0f * turn.spring()), lx = bx + 52 * kPx, ly = by + 6 * kPx;
    if (flare > 0.0f) glow(lx, ly, 330.0f, flare * 1.1f, mix(kLamp, acc, 120));
    // she is half asleep: by the time sounded, never by a hit, her head drifts to one shore and then the other, breathing, and now and then the tail goes over once
    const float gaze = sinf(time * 0.42f), aside = fabsf(gaze) < 0.5f ? 0.0f : (fabsf(gaze) - 0.5f) * (gaze > 0.0f ? 2.0f : -2.0f);
    const int dx = bx + 31 * kPx, dy = by + 10 * kPx, wags = sinf(time * 0.6f) > 0.8f, looks = aside > 0.25f ? 1 : aside < -0.25f ? -1 : 0;
    const int hx = dx + kPx + nearest(4.0f * aside), hy = dy - 8 * kPx + nearest(1.5f + 1.5f * sinf(time * 1.3f));
    const Figure &t = kDogTail[wags], &h = looks ? kDogLooks : kDogFaces;
    auto put = [&](const Figure& g, int x, int y, int flip = 0) { cv.figure(x, y, g.w, g.h, cast, g.x, g.y, acc, kLamp, flip); };
    put(t, dx - (wags ? 7 : 11) * kPx, dy + (wags ? 0 : 6) * kPx);
    put(kDog, dx, dy);
    put(h, hx, hy, looks < 0 ? Canvas::kMirror : 0);
    if (!looks) for (int e = 0; e < 2; ++e) cv.fill(hx + (6 + 4 * e) * kPx, hy + 3 * kPx, kPx, kPx, kDogCoat);   // count-ok: her two eyes, the lids half down
    put(kBoat, bx, by);
    if (flare > 0.0f) cv.fill(lx - 6, ly - 6, 12, 15, kWhite, nearest(255.0f * flare));
}

// ---- CHORUS on its own row (tools/art/chorus_sea.py): under the sea. The turtle is the dry sound, and the two copies are two shoals that swim
// after it: DELAY is how deep they go, DEPTH how far they rise and dive, RATE how often, WIDTH how far out of step the two are, FEEDBACK their
// shadows further down, RETURN how plain they are to see. TONE is how far the daylight reaches down, HPF how high the sand lies.
constexpr Figure kFishFig[] = {{8, 4, 14, 8}, {26, 4, 14, 8}}, kTurtle = {4, 24, 46, 32}, kBoatFig = {178, 8, 36, 26};
void chorusReef(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, const Backdrop& cast) {
    constexpr int kSurface = 102, kDry = 150, kFrom = 316, kSpan = kWidth - kFrom + 42, kFish = 9, kPx = scenes::kPx;
    constexpr float kTurn = 2.0f * scenes::kPi, kShownSec = 2.0f, kLatestMs = 45.0f;
    const float depth = real(FX_CHORUS, v, 1) / 100.0f, late = real(FX_CHORUS, v, 2), fb = real(FX_CHORUS, v, 3) / 100.0f, apart = 0.5f * kTurn * real(FX_CHORUS, v, 4) / 100.0f, back = real(FX_CHORUS, v, 7) / 100.0f, tone = v[5] / 127.0f;
    const scenes::Turn turn{f.turnMs, f.turnWay};
    // the daylight: its shafts, and the dark under them
    for (int i = 0; i < 4; ++i) {   // count-ok: four depths of murk
        const int dark = nearest(230.0f * (1.0f - tone) * (0.35f + 0.2f * (float)i));
        cv.fill(0, kSurface + 3 + i * 111, kWidth, 111, 0x081420, dark);
    }
    const int reach = nearest(330.0f * tone);
    for (int s = 0; s < 5; ++s)   // count-ok: five shafts
        for (int d = 0; d < reach; d += 15) cv.fill((330 + s * 138 - d * 2 / 5) / kPx * kPx, kSurface + 3 + d, (36 + (s & 1) * 24 + d / 8) / kPx * kPx, reach - d < 15 ? reach - d : 15, 0xd8f4e0, 40 - d / 11);
    const int high = v[6] * 150 / 127;   // HPF
    auto deep = [&](float x, int side, int again) {
        const float low = 150.0f * sqrtf(late * (again ? 1.8f : 1.0f) / kLatestMs), wave = 52.0f * depth * sinf(kTurn * real(FX_CHORUS, v, 0) * kShownSec * x + (side ? apart : 0.0f));
        const int y = kDry + 60 + nearest(low + wave), bed = 408 - high;
        return y < bed ? y : bed;   // over the sand
    };
    const float hitAt = f.tp.playing ? (float)f.hitAgeMs / (kShownSec * 1000.0f) : -1.0f;   // the hit goes across with them
    const int swum = (int)(f.runMs / 14 % (uint32_t)kSpan);
    const uint32_t tones[2] = {acc, 0xf0d8a8};   // count-ok: left, right
    for (int again = fb > 0.02f ? 1 : 0; again >= 0; --again)
        for (int side = 1; side >= 0; --side) {   // count-ok: left, right
            const int seen = nearest(255.0f * (0.12f + 0.88f * back) * (again ? 0.75f * fb : 1.0f)), size = again ? 190 : 256;
            for (int k = 0; k < kFish; ++k) {
                const int x = (k * kSpan / kFish + side * kSpan / (2 * kFish) + swum) % kSpan;
                const float u = (float)x / (float)kSpan;
                const bool lit = hitAt >= 0.0f && u < hitAt && u > hitAt - 0.09f;
                const int y = deep(u, side, again) + nearest(27.0f * turn.spring() * (k & 1 ? 1.0f : -1.0f)) - (lit ? 6 : 0);
                const Figure& g = kFishFig[(swum / 12 + k) & 1];
                cv.figure(kFrom - 42 + x, y - 12, g.w, g.h, cast, g.x, g.y, lit ? kWhite : tones[side], lit ? kWhite : mix(tones[side], kWhite, 120), 0, lit ? 255 : seen, 0, 0, size);
            }
        }
    // the sand
    if (high > 0) {
        int16_t *const lo = gColumns.a, *const hi = gColumns.a + kWidth / kPx;
        for (int i = 0; i < kWidth / kPx; ++i) {
            gColumns.pick[i] = 0;
            hi[i] = kHeight;
            lo[i] = (int16_t)(438 - high - nearest(9.0f * sinf((float)i * 0.045f) + 5.0f * sinf((float)i * 0.11f + 1.0f)) / kPx * kPx);
        }
        constexpr uint32_t kSand[] = {0x84744c, 0xb09868};   // the whole of it, then its lit edge
        for (const uint32_t c : kSand) {
            cv.columns(0, lo, hi, gColumns.pick, kWidth / kPx, c, c, kPx);
            for (int i = 0; i < kWidth / kPx; ++i) hi[i] = (int16_t)(lo[i] + 9);
        }
    }
    // the dry sound, a stroke with each hit, and the boat over it
    const float age = f.tp.playing ? (float)f.hitAgeMs : 10000.0f, stroke = age < 420.0f ? age / 420.0f : 1.0f;
    const int pose = stroke < 0.35f ? 2 : stroke < 0.7f ? 1 : 0, lift = nearest(18.0f * sinf(scenes::kPi * stroke) + 9.0f * turn.spring());
    constexpr int kTurtleX = 470;
    cv.figure(kTurtleX, kDry - 54 - lift, kTurtle.w, kTurtle.h, cast, kTurtle.x + 52 * pose, kTurtle.y, acc, mix(acc, kWhite, 120));
    if (age < 700.0f) for (int i = 0; i < 6; ++i) {   // count-ok: its bubbles
        const int y = kDry + 12 - nearest(age * (0.07f + 0.02f * (float)(i % 3))) + i * 5, r = 4 + i % 3 * 2;
        if (y > kSurface + 6) cv.stroke(kTurtleX - 6 - i * 13 + (i * 7 % 5) * 3, y, 2 * r, 2 * r, 2, 0xe0f4ec, false, 200, r);
    }
    cv.figure(650, kSurface + 9 - kBoatFig.h * kPx + nearest(4.0f * turn.spring()), kBoatFig.w, kBoatFig.h, cast, kBoatFig.x, kBoatFig.y, acc, kWhite);
}

}  // namespace

void drawFxScene(Canvas& cv, const Ui& ui, const UiFrameState& f, int effect, Box b, uint32_t acc) {
    const int16_t* v = fxValues(ui.project().fx, effect, ui.part());
    static constexpr core::UnitId kUnits[SLOT_EFFECTS] = {core::unit::FxDelay, core::unit::FxReverb, core::unit::FxChorus};
    if (const Backdrop* const cast = b.w == kWidth ? views::backdropOf(kUnits[effect] + kCast) : nullptr) {
        const uint32_t lane = kPartHex[ui.part()];
        if (effect == SLOT_DELAY) delayLake(cv, ui, f, v, lane, *cast);
        else if (effect == SLOT_REVERB) reverbFjord(cv, f, v, lane, *cast);
        else chorusReef(cv, f, v, lane, *cast);
        return;
    }
    if (effect == SLOT_DELAY) delayShore(cv, ui, f, v, b, acc);
    else if (effect == SLOT_REVERB) reverbTown(cv, f, v, b, acc);
    else chorusSea(cv, f, v, b, acc);
}

}  // namespace gfx::page
