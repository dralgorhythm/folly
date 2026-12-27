// The sampler's scenes: a beach at sundown, and Fern on it, a golden retriever. The two pages are the same beach.
// SAMPLE: the rocks in the shallows are the sample. A hit lights them where it reads, and Fern runs the stretch that plays, there and next time back.
//   SAMPLE    the rocks: how loud the sample is along its length; GAIN how tall they stand
//   START, END   the two stakes: the rocks between them are in the lane's colour
//   PLAY      what lies at END: a ball (ONESHOT), a gate (GATED), or a track of paws that goes back round to START (LOOP)
//   PITCH     how high the sun stands, FINE the bars of cloud across it
//   REVERSE   which way the light reads, and the stakes' pennants fly
// FILTER: the curve is a wave coming in, high where the filter lets the sound through. A hit throws it as far as ENV AMT does the filter.
//   MODEL, CUTOFF, RESO, HPF   the wave
//   ENV AMT   how high the kite flies; the pale crest behind is where a hit throws the wave
//   DRIVE     the campfire
// The wave, the fire and the kite answer every hit; you with the kite, and Fern, only now and then. The place and all in it: tools/art/beach.py.
#include <string.h>

#include "app/Params.h"
#include "app/SampleLib.h"
#include "gfx/SampleWave.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"
#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {
namespace {

using app::cutHz;

enum { SAMPLE, START, END, PLAY, PITCH, FINE, REVERSE, GAIN };   // count-ok: PG_SMP's knobs (app/Params.cpp)
enum { MODEL, CUTOFF, RESO, DRIVE, ENV, HPF, ENV2, WHEEL };      // count-ok: PG_SFLT's (app::pageKnob)

// Where tools/art/beach.py paints the beach, in page pixels.
constexpr int kHorizon = 222, kShallows = 300, kSand = 414;
constexpr int kLeft = 80, kBar = 5, kRowW = kSampleBars * kBar;
constexpr uint32_t kLazy = 100;         // ms: what moves less than two pixels in that long is drawn again only that often
constexpr int kFine = Canvas::kFine;    // a crest glides between the pixels
constexpr float kOctaves = 9.965784f;   // 20 Hz to 20 kHz, the page's width
constexpr Figure kRuns[] = {{6, 2, 43, 21}, {52, 4, 43, 23}, {98, 3, 43, 23}, {144, 2, 43, 25}}, kSits = {193, 1, 26, 29}, kLooksUp[] = {{225, 0, 25, 30}, {257, 0, 25, 30}}, kLies[] = {{6, 32, 37, 21}, {46, 32, 37, 21}};
constexpr Figure kSunFig = {178, 33, 45, 45}, kKiteFig = {233, 34, 23, 33}, kFires[] = {{6, 74, 24, 30}, {34, 74, 24, 30}, {62, 74, 24, 30}, {90, 74, 24, 30}};
constexpr Figure kLogs = {126, 97, 26, 7}, kTent = {160, 78, 41, 26}, kStake = {211, 81, 18, 43}, kBall = {234, 84, 8, 8}, kGate = {248, 82, 31, 22}, kPaw = {288, 87, 5, 5};
// You at the kite, a window every kHoldStep: waiting (a breath, the wind in the scarf), letting the string up further and further, hauling it in
constexpr Figure kHolds = {8, 137, 22, 39};
constexpr int kHoldStep = 35, kWaits = 4, kUps = 3, kPulls = 2;   // count-ok: the poses tools/art/beach.py paints
constexpr struct { int8_t x, up; } kHand[] = {{18, 22}, {18, 22}, {18, 22}, {18, 22}, {17, 25}, {17, 29}, {17, 31}, {19, 19}, {20, 16}};   // where each has the string: from its left, over its foot
static_assert(sizeof kHand / sizeof *kHand == kWaits + kUps + kPulls, "a hand for each pose");
constexpr uint32_t kRock = 0x2c2c4c, kWater = 0x2c5078, kLit = 0xfff6e6, kCloud = 0x86506e, kGlint = 0xf0b078, kFoam = 0xf0ece8, kDeep = 0x24406a, kMidSea = 0x33638a, kShoal = 0x4c8ca0, kFace = 0x4888a0, kFlame = 0xf8a850, kSea = 0x5a5c7c, kRed = 0xd8583c;

float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

// A figure whose foot stands at (x, y), its middle at x.
void stand(Canvas& cv, const Backdrop& cast, const Figure& f, int x, int y, uint32_t c, uint32_t lit, int size = 256, int flip = 0, int moves = 0, int phase = 0) {
    cv.figure(x - (f.w * size >> 8) * kPx / 2, y - (f.h * size >> 8) * kPx, f.w, f.h, cast, f.x, f.y, c, lit, flip, 255, moves, phase, size);
}

// A shadow on the sand, away from the sun: `rows` of it from (x, y), `w` wide and narrower further out, all in art pixels
void shade(Canvas& cv, int x, int y, int w, int rows) {
    constexpr int kSunAt = 215;
    for (int k = 0; k < rows; ++k) {
        const int n = w * (rows + 1 - k) / (rows + 1);
        cv.fill((x + (k + 1) * (x - kSunAt) / 64 - n / 2) * kPx, (y + k) * kPx, n * kPx, kPx, kRock, 90);
    }
}

// The surf's edge on the sand: it comes and goes by itself, and a hit sends it further up.
void surf(Canvas& cv, const Moves& moves) {
    const uint32_t ms = moves.runMs;
    int16_t* const ys = gColumns.a;
    const float in = 7.0f * swaying(ms, 5200) + 15.0f * ringing(moves, 260.0f, 700.0f), along = 2.0f * kPi * (float)(ms % 9000u) / 9000.0f;
    for (int x = 0; x < kWidth; ++x) ys[x] = (int16_t)(363 + nearest(in + 5.0f * sinf((float)x * 0.013f + along) + 3.0f * sinf((float)x * 0.0307f - along)));
    cv.curve(0, ys, kWidth, 2 * kPx, kFoam);
}

}  // namespace

void fernSits(Canvas& cv, const Backdrop& cast, int x, int y, uint32_t turnMs, bool right) {
    stand(cv, cast, Turn{turnMs, 0}.live() ? kLooksUp[turnMs / 120 & 1] : kSits, x, y, kLit, kLit, 256, right ? 0 : Canvas::kMirror);   // (none of the lane's colour is in her)
}

void beach(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const Turn turn{in.turnMs, in.turnWay};
    const int16_t* v = in.v;
    // the sun, as much of it as is over the sea, its bars of cloud and its road over the water
    const int sunX = 645, top = kHorizon - 78 - v[PITCH] * 5 / 2 - nearest(8.0f * turn.spring()), rows = (kHorizon - top + kPx - 1) / kPx;
    if (rows > 0) cv.figure(sunX - kSunFig.w * kPx / 2, top, kSunFig.w, rows < kSunFig.h ? rows : kSunFig.h, cast, kSunFig.x, kSunFig.y, lane, kLit);
    cv.fill(sunX - kSunFig.w * kPx / 2, kHorizon, kSunFig.w * kPx, kPx, kSea);   // (its last row may hang over)
    for (int k = 0; k < 3; ++k) cv.fill(sunX - 96 + 27 * k + v[FINE] * (k & 1 ? -1 : 2), kHorizon - 63 + 18 * k, 168 - 30 * k, 2 * kPx, kCloud);   // count-ok: three bars
    for (int k = 0; k < 6; ++k) {   // count-ok: six glints
        const int w = 60 - 6 * k + nearest(15.0f * swaying(in.moves.runMs, 2600, 1.7f * (float)k));
        cv.fill(sunX - w, kHorizon + 6 + 12 * k, 2 * w, kPx, kGlint, 210 - 25 * k);
    }
    // where it plays, and where in it the last hit is
    const bool left = v[REVERSE] > 0;
    const float s = (float)v[START] / 127.0f, e0 = (float)v[END] / 127.0f, e = e0 > s + 0.004f ? e0 : s + 0.004f;   // as the sampler holds them apart
    const int xs = kLeft + nearest(s * (float)kRowW), xe = kLeft + nearest(e * (float)kRowW), from = left ? xe : xs, to = left ? xs : xe;
    const float once = v[PLAY] == 2 ? fminf(in.loopIn, 0.96f) : 0.0f;   // LOOP IN: that much of the way is gone once, and the paws and Fern go back only to there   // count-ok: LOOP
    const int turnAt = from + nearest(once * (float)(to - from)), ls = left ? xs : turnAt, le = left ? turnAt : xe;
    const float ms = sampleMs(in.samples, v[SAMPLE]) * (e - s) / exp2f(((float)v[PITCH] + (float)v[FINE] * 0.01f) / 12.0f);
    constexpr float kGlow = 460.0f;   // ms a place goes on glowing after it was read
    const bool loops = v[PLAY] == 2 && in.sounding, reads = in.playing && ms > 0.0f;
    // the rocks and what the shallows show of them
    if (const int8_t* wave = sampleWave(in.samples, v[SAMPLE])) {
        int16_t *const up = gColumns.a, *const foot = gColumns.b;
        uint8_t* const pick = gColumns.pick;
        const float tall = (float)v[GAIN] * 1.1f;
        const uint32_t hot = mix(lane, kLit, 150);
        for (int mirror = 0; mirror < 2; ++mirror) {   // count-ok: the rocks over the water, then their likeness in it
            for (int i = 0; i < kRowW; ++i) {
                const int b = i / kBar, after = b + 1 < kSampleBars ? wave[b + 1] : wave[b], next = (float)(after - wave[b]) * tall > 127.0f * (float)kHitFront ? wave[b] : after, h = kPx + nearest((float)(wave[b] * kBar + (next - wave[b]) * (i % kBar)) * tall / (127.0f * (float)kBar));
                up[i] = (int16_t)(mirror ? kShallows + 6 : kShallows - h);
                foot[i] = (int16_t)(mirror ? kShallows + 6 + h * 2 / 5 : kShallows);
                pick[i] = kLeft + i < xs || kLeft + i >= xe;
            }
            cv.columns(kLeft, up, foot, pick, kRowW, mirror ? mix(lane, kWater, 70) : mix(lane, kRock, 150), mirror ? mix(kRock, kWater, 90) : kRock);
            if (!reads) continue;
            // the light where it reads: it comes up as the hit goes by and fades behind it, in steps, so a short sample is a wave of light too
            memset(pick, 0, sizeof gColumns.pick);
            struct Step { float to; int lit; };
            static constexpr Step kSteps[] = {{45.0f, 80}, {90.0f, 170}, {200.0f, 255}, {290.0f, 180}, {380.0f, 110}, {kGlow, 50}};
            const float pace = (float)(to - from) / ms;   // px a ms
            const uint32_t still = mirror ? mix(lane, kWater, 70) : mix(lane, kRock, 150), bright = mirror ? mix(hot, kWater, 140) : hot;
            for (int h = 1; h >= 0; --h) {   // count-ok: what the hit before it left, then this one
                const float gone = (float)in.moves.past[h], cut = h ? (float)in.moves.past[0] : 0.0f;   // (a hit ends the one before)
                const float again = ms * (1.0f - once);
                const int laps = loops && gone > ms ? 1 + (int)((gone - ms) / again) : 0;
                for (int lap = laps; lap >= 0 && lap > laps - 2; --lap) {   // this time through, and the end of the last
                    const int head = from + nearest((gone - (float)lap * again) / ms * (float)(to - from));
                    float t = 0.0f;
                    for (const Step& step : kSteps) {
                        const float t0 = t > cut ? t : cut;
                        t = step.to;
                        if (step.to <= t0) continue;
                        int a = head - nearest(t0 * pace), b = head - nearest(step.to * pace);
                        if (a > b) { const int c = a; a = b; b = c; }
                        a = (a < xs ? xs : a) - kLeft, b = (b > xe ? xe : b) - kLeft;
                        if (b > a) cv.columns(kLeft + a, up + a, foot + a, pick, b - a, mix(bright, still, step.lit), still);
                    }
                }
            }
        }
        for (int k = 0; k < 4; ++k) cv.fill(kLeft + nearest(9.0f * swaying(in.moves.runMs, 3400, 1.3f * (float)k)), kShallows + 15 + k * 12, kRowW, kPx, kWater);   // count-ok: four ripples across them
    }
    surf(cv, in.moves.every(kLazy));
    // what END does, and the stakes
    constexpr int kFeet = kSand / kPx;
    for (const int at : {xs, xe}) shade(cv, at / kPx, kFeet, 3, 6);
    if (v[PLAY] == 0) shade(cv, xe / kPx + 11, kFeet, 8, 3);
    if (v[PLAY] == 0) stand(cv, cast, kBall, xe + 33, kSand, lane, kLit);
    else if (v[PLAY] == 1) stand(cv, cast, kGate, xe + 45, kSand, lane, kLit);
    else {
        const int span = 26 * (le - ls) / kRowW, paws = span > 4 ? span : 4;   // as far apart on a short lap as on a long one
        for (int k = 0; k <= paws; ++k) {
            const float a = kPi * (float)k / (float)paws;
            cv.figure((ls + le) / 2 + nearest(cosf(a) * (float)(le - ls) * 0.5f), kSand - 12 + nearest(sinf(a) * 33.0f) + (k & 1) * 9, kPaw.w, kPaw.h, cast, kPaw.x, kPaw.y, mix(lane, kRock, 90), kLit);
        }
    }
    const int flip = left ? Canvas::kMirror : 0, blows = nearest(3.0f * fabsf(turn.spring()));
    cv.figure(left ? xs - kStake.w * kPx + 6 : xs - 6, kSand - kStake.h * kPx, kStake.w, kStake.h, cast, kStake.x, kStake.y, 0x70c080, 0xc0f0b8, flip, 255, blows);
    cv.figure(left ? xe - kStake.w * kPx + 6 : xe - 6, kSand - kStake.h * kPx, kStake.w, kStake.h, cast, kStake.x, kStake.y, kRed, kGlint, flip, 255, blows);
    // Fern: a hit sends her from the stake she sits at to the other one, at a dog's pace; she waits there for the next
    // (from stake to stake whichever way the sample plays: REVERSE turns her round where she sits, and never carries her across the sand)
    const float far = (float)(le - ls), long_ = clampf(fabsf(far) * 3.0f, 500.0f, (float)Moves::kSlowMs - 100.0f), gone = (float)in.moves.slow.ms / long_;
    const bool back = !(in.moves.slow.n & 1), runs = gone < 1.0f, faces = runs ? back : back != left;
    const float u = strides(gone), at = back ? 1.0f - u : u;
    const int x = ls + nearest(at * far), way = nearest(fabsf(u * far));
    shade(cv, x / kPx, kFeet, 26, 2);
    if (runs) stand(cv, cast, kRuns[way / 27 & 3], x, kSand, lane, kLit, 256, faces ? Canvas::kMirror : 0);
    else fernSits(cv, cast, x, kSand, in.turnMs, faces);   // turned round to where she came from
}

void beachWave(Canvas& cv, const HitFaceIn& in, uint32_t lane) { beachMix(cv, in, lane, 0.0f, 0.0f); }

void beachMix(Canvas& cv, const HitFaceIn& in, uint32_t lane, float bits, float rate, float keepHz, float grit) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const int16_t* v = in.v;
    const Turn turn{in.turnMs, in.turnWay};
    const uint32_t ms = in.moves.runMs;
    const Moves slow = in.moves.every(kLazy);
    auto thrown = [](const Moves& m) { return ringing(m, 70.0f, 260.0f); };
    const float hit = thrown(in.moves), drive = (float)v[DRIVE] / 127.0f, high = (float)(v[ENV] + v[ENV2]) / 127.0f, flies = high < 1.0f ? high : 0.75f + 0.25f * high;
    float base = (float)cutHz(v[CUTOFF]), k = 1.0f / (0.5f + (float)v[RESO] * 14.0f / 127.0f), hp = v[HPF] > 0 ? (float)cutHz(v[HPF]) / 8.0f : 0.0f;
    constexpr int kFoot = 345;
    constexpr float kSecond = 0.74f, kThird = 0.36f;   // of the wave's height: where its middle tone and its dark one begin
    constexpr float kSqrt2 = 1.4142136f, kRest = 114.0f;   // px: how high it stands where the filter lets all through
    int16_t *const ys = gColumns.a, *const rise = gColumns.b;
    auto wave = [&](float env, float swell, uint32_t at) {   // the filter's curve with that much of a hit's envelope on it (as audio/Sampler.cpp throws it), and a swell running along it
        const float cut = clampf(base * (1.0f + env * high * 6.0f), 20.0f, 18000.0f), run = 2.0f * kPi * (float)(at % 3600u) / 3600.0f;
        const float block = rate > 0.0f ? 3.0f + 87.0f * rate : 0.0f;   // px: as wide as RATE holds a sample
        const float tall = 6.0f + 40.0f * bits, edge = kRest - 0.5f * tall;   // px: BITS' terraces, an edge where the wave rests, so that it always runs over one
        int held = -1;
        for (int s = 0; s < kWidth; ++s) {
            const int b = block > 0.0f ? (int)((float)s / block) : s, x = block > 0.0f ? nearest(((float)b + 0.5f) * block) : s;
            if (b == held) { rise[s] = rise[s - 1]; continue; }
            held = b;
            const float hz = 20.0f * exp2f(kOctaves * (float)x / (float)kWidth), r = hz / cut, a = 1.0f - r * r, d = a * a + k * k * r * r;
            float m = (v[MODEL] == 0 ? 1.0f : v[MODEL] == 1 ? k * k * r * r : r * r * r * r) / d;   // power
            if (hp > 0.0f) m *= hz * hz / (hz * hz + hp * hp);
            if (keepHz > 0.0f) {   // what is under it goes round the filter and joins it again (fx/LowCut.h take): both filters, phase and all
                const float q = hz / keepHz, n = v[MODEL] ? -r * r : 1.0f, re = a - q * q * n, im = k * r + kSqrt2 * q * n;
                m = (re * re + im * im) / (d * (1.0f + q * q * q * q));
            }
            const float h = clampf(kRest + 30.0f * log10f(m > 1e-6f ? m : 1e-6f), 0.0f, 195.0f);   // 3 px a dB
            const float up = h + swell * (h < 60.0f ? h / 60.0f : 1.0f) * sinf((float)x * 0.019f - run);
            rise[s] = (int16_t)nearest((float)kFine * (bits > 0.0f ? stair(up - edge, tall, bits < 0.2f ? 5.0f * bits : 1.0f) + edge : up));
        }
    };
    auto shown = [&](float part) { for (int x = 0; x < kWidth; ++x) ys[x] = (int16_t)(kFoot * kFine - nearest((float)rise[x] * part)); };
    if (v[WHEEL] > 0) {   // a line in the air: where a keyboard's mod wheel, all the way up, opens it
        const float at = base;
        base *= exp2f(2.0f * (float)v[WHEEL] / 127.0f);
        wave(0.0f, 0.0f, 0);
        base = at;
        shown(1.08f);   // (clear of the crest, so that its first click shows)
        cv.line(0, ys, kWidth, kPx, mix(kFoam, kDeep, 110));
    }
    if (high > 0.0f) {   // behind, where a hit throws it
        wave(1.0f, 0.0f, 0);
        shown(1.0f);
        cv.line(0, ys, kWidth, kPx, mix(kFoam, kFace, 150), kFoot, kFace, 70);
    }
    auto comes = [&](const Moves& m) { wave(thrown(m), 3.5f + 5.0f * thrown(m) + 8.0f * fabsf(turn.spring()), m.runMs); };
    comes(in.moves);
    shown(1.0f);
    cv.line(0, ys, kWidth, 8, kFoam, kFoot, mix(lane, kShoal, 40), 255);   // the water in three tones: light where it is thin under the foam, dark at its foot
    wave(0.0f, 3.5f, slow.runMs);   // (a hit throws the crest; the water under it stays)
    const auto step = [&](float part) { for (int x = 0; x < kWidth; ++x) ys[x] = (int16_t)(kFoot - nearest((float)rise[x] * part / (float)(kPx * kFine)) * kPx); };   // in art pixels: it stands still while the swell is small
    step(kSecond);
    cv.curve(0, ys, kWidth, kPx, mix(lane, kMidSea, 40), kFoot, mix(lane, kMidSea, 40), 255);
    step(kThird);
    cv.curve(0, ys, kWidth, kPx, mix(lane, kDeep, 30), kFoot, mix(lane, kDeep, 30), 255);
    const float part = (float)(slow.runMs % 9000u) / 9000.0f, climbs = 0.12f + 0.7f * part;   // a glint climbs its face, from the foot up into the foam
    step(climbs);
    cv.curve(0, ys, kWidth, 2 * kPx, mix(mix(lane, 0x6cb0b4, 40), mix(lane, climbs > kSecond ? kShoal : climbs > kThird ? kMidSea : kDeep, 40), nearest(200.0f * sinf(kPi * part))));
    comes(in.moves);
    shown(1.0f);
    for (int i = 0; i < 6 && hit > 0.15f; ++i) {   // count-ok: spray, off the crest where it breaks
        const int x = 75 + i * 150, up = nearest(hit * (18.0f + 9.0f * (float)(i * 7 % 4)));
        if (rise[x] > 30 * kFine) cv.fill(x + nearest(30.0f * (1.0f - hit)), ys[x] / kFine - up, 2 * kPx, 2 * kPx, kFoam, nearest(255.0f * hit));
    }
    surf(cv, slow);
    // the camp: a tent, the fire with sparks over it, and Fern, who looks up at the kite now and then and else lies there wagging
    constexpr int kFireX = 330, kKiteFoot = 597;
    shade(cv, 40, 142, 40, 6);
    shade(cv, 154, 142, 28, 3);
    shade(cv, 199, 142, 13, 6);
    stand(cv, cast, kTent, 120, kSand + 6, lane, kLit);
    const int big = 84 + v[DRIVE] * 200 / 127 + nearest(40.0f * turn.spring() + 60.0f * hit + 9.0f * swaying(ms, 700)), glow = grit > 0.0f ? 33 + nearest((float)(9 + v[DRIVE] * 5 / 4 + nearest(24.0f * hit)) * grit) : 0;   // (GRIT MIX: how far its light lies on the sand, and DRIVE alone the fire)
    for (int i = 0; i < 3 && glow > i * 15; ++i) cv.fill(kFireX - glow - (v[DRIVE] & 3) + i * 15, kSand + 6 + i * 6, 2 * glow - i * 30, 2 * kPx, kFlame, 200 - 40 * i);   // count-ok: its light on the sand
    stand(cv, cast, kFires[ms / 130 & 3], kFireX, kSand, lane, kLit, big);
    stand(cv, cast, kLogs, kFireX, kSand + 6, lane, kLit, 210);
    for (int i = 0; i < 6; ++i) {   // count-ok: sparks
        const float up = (float)((ms + (uint32_t)i * 367u) % 2200u) / 2200.0f;
        if ((float)i < 6.0f * drive && ms) cv.fill(kFireX - 9 + nearest(18.0f * sinf(5.0f * up + (float)i * 2.0f)), kSand - big / 3 - nearest(120.0f * up), kPx + (i & 1) * 2, kPx + (i & 1) * 2, kFlame, nearest(255.0f * (1.0f - up)));
    }
    const Moves::Act& act = in.moves.slow;
    const bool doing = act.ms < 1800u, up = turn.live() || (doing && act.n % 3 == 1);
    const int wags = doing || turn.live() ? (int)((doing ? act.ms : in.turnMs) / 150u) & 1 : 0;
    stand(cv, cast, up ? kLooksUp[wags] : kLies[wags], 462, kSand + 9, lane, kLit);
    // you fly the kite: pull it in with some hits, let it up with others, and mostly just hold it. It sways in the wind and dances with every hit
    const float does = act.n % 3 == 2 ? 1.0f : act.n % 6 == 3 ? -1.0f : 0.0f, hold = clampf(1.7f * (does * bout(act.ms, 0, 2200) - turn.spring()), -1.0f, 1.0f);   // 1 the string let all the way up, -1 hauled in
    const int far = hold > 0.0f ? nearest(hold * (float)kUps) : nearest(hold * (float)kPulls);
    const int pose = far > 0 ? kWaits + far - 1 : far < 0 ? kWaits + kUps - far - 1 : (int)(slow.runMs / 600u % kWaits);
    stand(cv, cast, {(int16_t)(kHolds.x + pose * kHoldStep), kHolds.y, kHolds.w, kHolds.h}, kKiteFoot, kSand + 6, lane, kLit);
    const int hx = kKiteFoot - kHolds.w * kPx / 2 + kHand[pose].x * kPx, hy = kSand + 6 - kHand[pose].up * kPx;
    const float wide = 24.0f + 42.0f * flies;
    const int kx = 768 + nearest(wide * swaying(ms, 5200) + 14.0f * swaying(ms, 1900) + 54.0f * turn.spring() + 30.0f * hit), ky = 282 - nearest(108.0f * flies + (15.0f + 15.0f * flies) * swaying(ms, 2600, 1.2f) + 33.0f * hit + 24.0f * fabsf(turn.spring()));
    constexpr int kKnots = 20;
    for (int i = 1; i <= kKnots; ++i) {   // the string hangs a little, and draws tight as the kite pulls
        const float u = (float)i / (float)kKnots;
        cv.fill(hx + nearest((float)(kx - hx) * u), hy + nearest((float)(ky - hy) * u + 24.0f * (1.0f - hit) * sinf(kPi * u)), kPx, kPx, kFoam);
    }
    const auto tailX = [&](float i) { return kx + nearest(((6.0f + 2.5f * i) * swaying(slow.runMs, 1300, -0.9f * i) * fminf(i, 1.0f) - 5.0f * i * turn.spring()) / (float)kPx) * kPx; };
    for (int k = 0; k <= 24; ++k) cv.fill(tailX(0.25f * (float)k) - 1, ky + 45 + k * 3, kPx, kPx, 0xb89070);   // count-ok: the cord of its tail, from the kite's foot down
    for (int i = 1; i <= 6; ++i) {   // count-ok: and the bows on it, each after the one before
        const int x = tailX((float)i);
        const uint32_t c = i & 1 ? kRed : kFoam;
        cv.fill(x - 10, ky + 42 + i * 12, 6, 9, c);
        cv.fill(x + 5, ky + 42 + i * 12, 6, 9, c);
        cv.fill(x - 4, ky + 45 + i * 12, 9, kPx, c);
    }
    stand(cv, cast, kKiteFig, kx, ky + 48, lane, kLit, 256, 0);
}

}  // namespace scenes
}  // namespace gfx
