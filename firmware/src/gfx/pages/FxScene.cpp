// The effects a send slot can hold, as places (N7): the whole page on the slot's own row, a window of it on the desk and in SETUP. Time runs from
// left to right, or from near to far, and what is sounding lights.
#include "app/FxKinds.h"
#include "app/FxParams.h"
#include "fx/lane/LaneFx.h"
#include "fx/FxModels.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

namespace gfx::page {
namespace {

using scenes::nearest;
using scenes::round;

constexpr uint32_t kLamp = 0xffe9b0, kStone = 0xd8d4cc, kBrick = 0xb4533e;

// How dark a TONE of `v` leaves band `i` (0..3) of what fills the page, 1..0: the bands take the clicks in turns, so a turn is even to the eye and no
// click sends the whole water to the panel.
constexpr int kBands = 4;
float darkIn(int v, int i) { return 1.0f - (float)clampi((v + 1 + i) / kBands * kBands, 0, 127) / 127.0f; }

float real(int view, const int16_t* v, int i) { return (float)fxReal(fxDef(view, i), v[i]); }

enum DelayModel { DIGITAL, PINGPONG, TAPE, LORES, REVERSE, PITCH };
static_assert(PITCH == fx::kDelayModelCount - 1, "a kind of thing on the shore for each delay model");
enum ReverbModel { HALL, PLATE, ROOM, SPRING, CLOUD };
static_assert(CLOUD == fx::kReverbModelCount - 1, "a kind of skyline for each reverb model");

// ---- DELAY (tools/art/delay_lake.py): a lake at dusk that hands every hit back. The lighthouse is the hit, and a boat is an echo: always the same one again, each smaller and further out, and its sail lights up as it sounds. TIME is how far apart they sail,
// FEEDBACK how many come, RETURN how large the first is. SPREAD pulls what the water mirrors out of line, and with PINGPONG every other one sails the other way in a
// row of its own. TONE is the daylight: low, the lake lies dark and the boats go into the dusk, the far ones first; MOD sets water and boats rocking, HPF is the
// mist that lies on the water. On our side the keeper holds up a lantern to a boat that sets out, now and then. MODEL is the boat: clean sails, TAPE an old one with a ribbed sail that pales with AGE, LORES one of coarser and coarser pixels.
constexpr Figure kBoats[2][3] = {{{4, 4, 44, 52}, {4, 60, 28, 32}, {4, 96, 17, 19}}, {{54, 4, 44, 52}, {54, 60, 28, 32}, {54, 96, 17, 19}}}, kLight = {190, 1, 38, 65}, kGlowing = {243, 1, 17, 17};
constexpr Figure kKeeper = {104, 72, 29, 51}, kLanding = {104, 125, 56, 17};
constexpr struct { int8_t x, y; } kHeld[] = {{25, 38}, {25, 34}, {26, 31}, {26, 27}, {26, 24}, {26, 20}, {26, 16}};   // the keeper's lantern, low to high: one window beside the other
constexpr Figure kBalloon[] = {{178, 4, 7, 10}, {164, 4, 11, 15}, {146, 4, 15, 20}, {124, 4, 19, 25}};
// TIME as the lake shows it: another MODE's, a click away, slides there in six pictures. (At either end of the list a turn may have changed
// nothing, so there it is just where it is.)
float apartMs(const UiFrameState& f, const int16_t* v, int bpm) {
    constexpr float kSlideMs = 200.0f;
    const float to = (float)delayMs(v[0], v[1], bpm), left = 1.0f - ((float)f.turnMs + 16.0f) / kSlideMs;
    const DelayTime was = delayTimeTurned({v[0], v[1]}, -f.turnWay, bpm);
    if (f.active != 0 || left <= 0.0f || (!was.mode && !v[0])) return to;
    return to + ((float)delayMs(was.mode, was.time, bpm) - to) * left * left * (3.0f - 2.0f * left);
}

// `ms`: from one echo to the next. A lane's DELAY has two of its own: `spread`, the right ear's echoes in a row nearer to us, which sail the other way and up to half an
// echo later, and `smear`, which has what the water mirrors run out, the later the more
void delayLake(Canvas& cv, int bpm, float ms, const UiFrameState& f, const int16_t* v, uint32_t acc, const Backdrop& cast, float spread = 0.0f, float smear = 0.0f) {
    constexpr int kSecond = 5;   // boats in the right ear's row
    constexpr int kLine = 288, kLightX = 346, kFrom = kLightX + 8, kMost = 32, kPx = scenes::kPx, kLampX = kLightX + 2 * kPx, kLampY = 41 * kPx;
    constexpr uint32_t kMist = 0x8c7898, kDusk = 0x3c4468, kWorn = 0x9890ac;
    const int model = clampi(v[kFxModel], 0, fx::kDelayModelCount - 1);
    const float beat = 60000.0f / (float)bpm, window = beat * cap::kStepsPerBar / cap::kStepsPerBeat;
    const float fb = real(FX_DELAY, v, 2) / 100.0f, dark = 1.0f - v[3] / 127.0f, early = 0.25f * real(FX_DELAY, v, 4) / 100.0f, back = real(FX_DELAY, v, 7) / 100.0f, own = (float)v[kFxCharacter] / 127.0f;
    const scenes::Turn turn{f.turnMs, f.turnWay};
    const int swing = nearest(15.0f * v[5] / 127.0f), sway = (int)(f.moves.runMs / 60) & 31;
    const float worn = model == TAPE ? own : 0.0f, rocks = (float)v[5] / 127.0f, blows = (float)(f.moves.runMs % 1256637u) * 0.0025f;
    // a short TIME takes far more of the lake than its share, or its boats would lie in a heap, and at a long one there is still room for what FEEDBACK brings
    const float gap = 167.0f * powf(ms / window, 0.253f);
    struct Boat { float level, size; int x, foot; } boat[kMost + 1];   // [0]: the lighthouse, where the sound comes from
    boat[0] = {1.0f, 1.0f, kLightX, kLine};
    int n = 0;
    for (float l = back; n < kMost && l * 186.0f >= 5.0f; l *= fb) {
        const float size = powf(l, 0.42f), x = (float)kFrom + gap * (float)(n + 1);
        if (x > (float)kWidth + 30.0f) break;
        const float glow = scenes::ringing(f.moves, 110.0f, 190.0f, ms * (float)(n + 1)), rock = rocks * sinf(blows + 1.9f * (float)n);
        ++n;
        const int row = model == PINGPONG && !(n & 1) ? nearest(10.0f * own) : 0;   // CROSS: how far out of the others' line it lies
        boat[n] = {l, size, nearest(x + 5.0f * rock), kLine + nearest((78.0f + 2.0f * (float)row) * size - 9.0f * glow - 9.0f * turn.spring() * (n & 1 ? 1.0f : -0.6f) + 7.0f * rocks * cosf(1.3f * blows + 2.3f * (float)n))};
    }
    for (int i = 0; i < kBands; ++i) {   // the lake
        const int deep = 42;
        cv.fill(0, kLine + i * deep, kWidth, i < kBands - 1 ? deep : kHeight - kLine - i * deep, 0x101830, nearest(130.0f * darkIn(v[3], i)));
    }
    const uint32_t up = mix(acc, kWhite, 120);
    const int mist = nearest(108.0f * v[6] / 127.0f);
    for (int i = 0; i < 3 && mist > 0; ++i) cv.fill(0, kLine - mist * (3 - i) / 6, kWidth, mist * (3 - i) / 3 + 3 * i, kMist, 80);   // count-ok: three layers of it
    for (int k = n; k >= 1; --k) {   // the near ones sail before the far
        const Boat& b = boat[k];
        const float age = (float)(k - 1) / (float)k, at = ms * (float)k;
        const int fog = 255 - nearest(110.0f * dark * age), lost = 255 - nearest(200.0f * dark * (0.55f + 0.45f * age));
        for (int side = 1; side >= 0; --side) {   // count-ok: the right side in the water, the left over it
            const float glow = scenes::ringing(f.moves, 110.0f, 190.0f, side ? at * (1.0f - early) : at);
            const float faded = worn * (0.5f + 0.45f * age);   // AGE takes the tone away, the later the more
            const uint32_t c0 = mix(mix(kWhite, side ? mix(acc, kDusk, 190) : acc, nearest(150.0f * glow)), kDusk, lost), l0 = mix(mix(kWhite, side ? mix(up, kDusk, 170) : up, nearest(255.0f * glow)), kDusk, lost);
            const uint32_t c = mix(kWorn, c0, nearest(200.0f * faded)), l = model == LORES ? mix(kWhite, l0, nearest(200.0f * own)) : mix(kStone, l0, nearest(110.0f * faded));   // (CRUSH: harder colours too)
            const int x = b.x - (side ? nearest(gap * early) : 0), flip = side ? Canvas::kUpset : 0;
            if (model == PITCH) {
                static constexpr int8_t kSemis[fx::kPitchStopCount] = {-12, -7, -5, 0, 5, 7, 12};   // fx::kPitchStopNames
                const Figure& e = kBalloon[clampi((int)(b.level * 4.0f), 0, 3)];
                const int high = clampi(96 + k * kSemis[nearest(own * (float)(fx::kPitchStopCount - 1))] * 2, e.h * kPx, 200) + nearest(15.0f * glow);
                cv.fill(x, side ? kLine : kLine - high + e.h * kPx, 1, high - e.h * kPx, side ? mix(kStone, kDusk, 90) : kStone);
                cv.figure(x - e.w * kPx / 2, side ? kLine + (high - e.h * kPx) * 3 / 4 : kLine - high, e.w, e.h, cast, e.x, e.y, c, l, flip, side ? fog * 190 / 255 : fog, side ? swing : swing / 4, sway + k);
                continue;
            }
            const float whole = 0.92f * b.size;
            const int drawn = whole > 0.62f ? 0 : whole > 0.36f ? 1 : 2;   // count-ok: the sheet's sizes, 52 rows, 32 and 19
            const Figure& e = kBoats[model == TAPE][drawn];
            const bool about = model == REVERSE || (model == PINGPONG && !(k & 1) && own >= 0.5f);   // sailing the other way
            // LORES: its CRUSH makes a boat of fewer and larger pixels, the later the sooner
            constexpr int kLargest = 15;
            static Backdrop coarse[kLargest + 1];
            const int px = model == LORES ? clampi(nearest(3.0f + 9.0f * own + 1.4f * own * (float)k), kPx, clampi((int)(156.0f * whole) / 12, kPx, kLargest)) : kPx;   // count-ok: twelve rows at least
            coarse[px] = cast;
            coarse[px].art = (uint8_t)px;
            const int tall = clampi(nearest(156.0f * whole / (float)px), 5, e.h), size = (tall * 256 + e.h - 1) / e.h, high = tall * px, left = x - (e.w * size >> 8) * px / 2;   // (whole rows, or its hull's last is lost)
            const int sy = side ? e.h * (k > 1 ? 5 : 2) / 8 : 0, y = side ? b.foot - px : b.foot - high, alpha = side ? fog * 110 / 255 : fog;   // (the far ones are only touched in: water that moves is what this page costs)
            const auto sail = [&](int off, int a) { cv.figure(left + off, y, e.w, e.h - sy, coarse[px], e.x, e.y + sy, c, l, flip | (about ? Canvas::kMirror : 0), a, side ? 3 + swing + nearest(9.0f * smear) : 0, sway + k, size); };
            if (own > 0.02f && model != TAPE && model != PINGPONG && model != LORES)   // SMEAR, SWELL: what it drags along
                for (int g = model == DIGITAL ? 1 : 2; g; --g) sail(-nearest((float)g * 27.0f * own), alpha / (1 + g));
            const float runs = smear * (0.5f + 0.5f * age);
            if (side && smear > 0.0f) for (int way = -1; way <= 1; way += 2) sail(way * nearest(39.0f * runs), nearest((float)alpha * 0.6f));   // count-ok: to both sides
            sail(0, side ? nearest((float)alpha * (1.0f - 0.6f * runs)) : alpha);
            if (spread > 0.0f && !side && k <= kSecond) {
                const float glow2 = scenes::ringing(f.moves, 110.0f, 190.0f, at + 0.5f * spread * spread * ms);
                cv.figure(left + nearest(0.5f * gap * spread), y + nearest(33.0f * b.size) - nearest(9.0f * (glow2 - glow)), e.w, e.h, coarse[px], e.x, e.y, mix(mix(kWhite, acc, nearest(150.0f * glow2)), kDusk, lost), mix(mix(kWhite, up, nearest(255.0f * glow2)), kDusk, lost), about ? 0 : Canvas::kMirror, nearest((float)alpha * fminf(6.0f * spread, 1.0f)), 0, sway + k, size);
            }
            if (glow > 0.05f && !side) for (int r = 0; r < 2; ++r) {   // count-ok: the two rings round it
                const int wide = nearest((20.0f + 56.0f * (1.0f - glow)) * (0.4f + 0.6f * b.size)) + r * 24;
                cv.fill(x - wide, b.foot + 3 + r * 9, 2 * wide, kPx, r ? up : kWhite, nearest(glow * (float)(220 - r * 70)));
            }
        }
    }
    // the lighthouse, and its beam
    const int beam = nearest(150.0f * scenes::ringing(f.moves, 210.0f, 260.0f));
    cv.figure(kLightX - 57, kLine + 3, kLight.w, kLight.h * 3 / 4, cast, kLight.x, kLight.y + kLight.h / 4, acc, up, Canvas::kUpset, 110, 3 + swing, sway);
    const uint32_t air = mix(0xf0b468, 0x2c3860, beam);   // the air round it takes the light, from the sky's own colour up
    if (beam > 8) cv.figure(kLampX - 8 * kPx, kLampY - 8 * kPx, kGlowing.w, kGlowing.h, cast, kGlowing.x, kGlowing.y, air, air);
    cv.figure(kLightX - 57, kLine + 6 - kLight.h * kPx, kLight.w, kLight.h, cast, kLight.x, kLight.y, acc, up);
    for (int part = 0; part < 2 && beam > 8; ++part) {   // count-ok: its beam, a cone and a brighter one in it, a row at a time
        const int half = part ? 5 : 11, axis = kLampY / kPx;   // (a row more would light another row of tiles)
        for (int r = -half; r <= half; ++r) {
            const int x = kLampX + 5 * kPx + (kWidth - kLampX) * (r < 0 ? -r : r) / (half + 1) / kPx * kPx;
            cv.fill(x, (axis + r) * kPx, kWidth - x, kPx, kLamp, beam * (part ? 2 : 3) / 5);
        }
    }
    if (beam > 8) cv.fill(kLampX - 2 * kPx, kLampY - 2 * kPx, 4 * kPx, 4 * kPx, kWhite, beam * 3 / 2);   // the lamp itself
    // the keeper, on the end of a landing. An old man takes his time: at one hit in many (every third slow act, Moves::slow) the lantern goes up, is held, and comes down; with nothing played it hangs low
    constexpr int kStandX = 14 * kPx, kStandY = 95 * kPx, kHolds = sizeof kHeld / sizeof *kHeld;
    constexpr float kRaised = 1000.0f, kLowers = 1500.0f;   // ms
    const float act = f.moves.slow.n % 3 == 1 ? (float)f.moves.slow.ms : (float)Moves::kSlowMs;
    const float way = act < kRaised ? act / kRaised : act < kLowers ? 1.0f : fmaxf(1.0f - (act - kLowers) / ((float)Moves::kSlowMs - kLowers), 0.0f), held = way * way * (3.0f - 2.0f * way);
    const int pose = nearest((float)(kHolds - 1) * held);
    cv.figure(0, kStandY + (kKeeper.h - 6) * kPx, kLanding.w, kLanding.h, cast, kLanding.x, kLanding.y, acc, up);
    const uint32_t shines = mix(0xf0b468, 0x1c2846, nearest(150.0f * held));
    if (pose) cv.figure(kStandX + (kHeld[pose].x - 8) * kPx, kStandY + (kHeld[pose].y - 8) * kPx, kGlowing.w, kGlowing.h, cast, kGlowing.x, kGlowing.y, shines, shines);
    cv.figure(kStandX, kStandY, kKeeper.w, kKeeper.h, cast, kKeeper.x + pose * (kKeeper.w + 1), kKeeper.y, acc, up);
}

// ---- REVERB (tools/art/reverb_fjord.py): a fjord at night, in fog, and you in a boat on it. Later is farther off. A hit is the
// lantern: its ring goes out over the water, and shore after shore answers it, each later than the last, dimmer, and slower to go out, until the fog
// keeps the rest. DECAY is how many shores come out of the fog, how long each stays lit and how far its light reaches over the water; SIZE how far off
// they lie, small, or near and tall; PRE-DLY the open water before the first, WIDTH how far the two sides stand open, DAMP takes their light from white to
// ember, the far ones first, LOW CUT the fog lying on the water, MOD how it drifts, RETURN how bright
// the answers are. MODEL is what stands on the shores: a cathedral (DIFFUSE: more of them behind), a shipyard's steel (DIFFUSION), a village (EARLY:
// how large its near houses are), pylons and their wire (TENSION: how level it hangs), clouds that let stars go up (SHIMMER).
// The dog in the boat is half asleep, and you stroke her: nothing here hurries.
constexpr Figure kShores[] = {{0, 0, 112, 36}, {0, 36, 112, 36}, {0, 72, 112, 36}, {0, 108, 112, 36}, {0, 144, 112, 34}}, kHomes[] = {{118, 104, 112, 36}, {118, 140, 112, 36}, {230, 104, 88, 36}, {230, 140, 88, 36}}, kBanks[] = {{118, 0, 200, 27}, {118, 30, 200, 27}}, kGlow = {118, 63, 61, 34};
constexpr uint32_t kDogCoat = 0xa8481f;   // as DOG in tools/art/reverb_fjord.py
constexpr Figure kHull = {190, 57, 60, 15}, kLantern = {240, 73, 10, 18}, kDog = {252, 57, 15, 15}, kDogLooks = {268, 57, 17, 10}, kDogFaces = {286, 57, 17, 10}, kDogTail[] = {{268, 68, 16, 7}, {304, 57, 10, 15}};
constexpr Figure kStrokes[] = {{190, 74, 23, 22}, {214, 74, 23, 22}, {252, 77, 23, 22}, {277, 77, 23, 22}};   // you, a hand going over her back
static_assert(sizeof kShores / sizeof kShores[0] == fx::kReverbModelCount, "a shore for each reverb model");
// `loud`: how much more a hit lights than the shared REVERB's at its loudest (1: that). `wash`, a lane's DIFFUSION: at 1 a shore lights all at once and the fog with it; under
// that its houses light one after the other, each a slap of its own
void reverbFjord(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, const Backdrop& cast, float loud = 1.0f, float wash = 1.0f) {
    constexpr int8_t kHomeOf[] = {1, -1, 3, 0, -1, 2, 1, 3};   // which homes stand on each shore, the nearest first; -1 the model's landmark
    constexpr int kFar = 258, kMiddle = 640, kLayers = 8, kSlapped = 5, kPx = scenes::kPx, kWater = 156;   // y of the far end of the water, and how much nearer your feet are
    constexpr uint32_t kEmber = 0xd05010, kNight = 0x1c2444, kPale = 0xc4ccec, kFog = 0x7886b0, kFogTop = 0xa8b4d4;
    const int model = clampi(v[kFxModel], 0, fx::kReverbModelCount - 1);
    const float size = real(FX_REVERB, v, 0) / 100.0f, dec = real(FX_REVERB, v, 1) * 1000.0f, dampTop = model == SPRING ? (float)kSpringDampTop : 127.0f, dull = v[2] < dampTop ? 1.0f - v[2] / dampTop : 0.0f, late = real(FX_REVERB, v, 3), back = real(FX_REVERB, v, 7) / 100.0f, own = (float)v[kFxCharacter] / 127.0f;
    const bool frozen = v[1] == fxMax(fxDef(FX_REVERB, 1));
    const scenes::Turn turn{f.turnMs, f.turnWay};
    const float age = f.tp.playing ? (float)f.hitAgeMs : -1.0f, time = (float)(f.moves.runMs % 6000000u) * 0.001f;   // the fog and the boat go by the time sounded, so no hit ever sends them back
    auto near = [](float ms) { return 1.0f / (1.0f + 0.62f * log2f(1.0f + ms / 90.0f)); };   // how large a thing stands, as many ms away: 1 at your feet
    auto rowOf = [&](float n) { return kFar + nearest((float)kWater * n); };
    auto open = [&](float n) { return 12.0f + (70.0f + 390.0f * v[4] / 127.0f) * powf(n, 1.6f); };   // half the open water there
    const int glints = 2 + nearest(11.0f * (float)v[1] / 127.0f + 2.0f * (loud - 1.0f));
    const uint32_t fogDim = mix(kFog, kNight, 150);   // a bank no light falls on
    const float mod = v[5] / 127.0f, fall = (20.0f + 0.15f * (dec < 30000.0f ? dec : 30000.0f)) * (0.8f + 0.2f * loud);   // how long an answer stays lit
    // the round a light makes in fog: three, one in the other, so that it thins out to its edge
    auto glow = [&](int x, int y, float size, float strong, uint32_t c) {
        for (int i = 0; i < 3; ++i) {   // count-ok: its rounds
            const int gs = nearest(size * (1.0f - 0.27f * (float)i));
            cv.figure(x - (kGlow.w * gs >> 8) * kPx / 2, y - (kGlow.h * gs >> 8) * kPx / 2, kGlow.w, kGlow.h, cast, kGlow.x, kGlow.y, c, c, 0, nearest(0.36f * strong), 0, 0, gs);
        }
    };
    // A picture sends about half of what the hits light: the shores take turns, in two sets that cost about the same, and each keeps the light it had at `litMs`
    // until its next. (One that is long past belongs to another page.)
    constexpr uint32_t kLongPast = 150;
    static uint32_t litMs[2], pictures;   // count-ok: the two sets
    ++pictures;
    for (uint32_t set = 0; set < 2; ++set) if (set == pictures % 2u || f.moves.runMs - litMs[set] > kLongPast) litMs[set] = f.moves.runMs;   // count-ok: the two sets
    for (int k = kLayers - 1; k >= 0; --k) {   // the far ones first
        const float at = 30.0f * exp2f((float)k + 5.0f * size - 2.7f) + late;
        const uint32_t seenMs = litMs[k == 1 || k == 3];   // the two that light the most, on the left, are a set
        const float left = frozen ? 1.0f : 1.0f - at / dec, n = near(at);
        if (left <= 0.0f) continue;
        const float dulled = dull * (0.7f + 0.9f * (1.0f - n)), cold = dulled < 1.0f ? dulled : 1.0f, strong = left * (0.25f + 0.75f * back);
        const float swell = age < 0.0f ? 0.25f : scenes::ringing(f.moves, (fall < 600.0f ? 160.0f + 0.4f * fall : 400.0f) * loud, fall, at + (float)(f.moves.runMs - seenMs), frozen);   // stopped, they only glimmer; they go by tenths (below), so that few are sent again at once
        const float lit = fminf(floorf(10.0f * loud * swell * (0.2f + 0.8f * strong) * (1.0f - 0.4f * cold) + 0.5f) / 10.0f, 1.0f);
        const Figure& g = model == CLOUD || kHomeOf[k] < 0 ? kShores[model] : kHomes[kHomeOf[k]];   // the model's landmark on one shore near and one far, homes on the others, each its own
        const int s = 6 * nearest((float)kShores[0].w / (float)g.w * 430.0f / 6.0f * n * (1.4f - 0.7f * size) * (model == ROOM && k < 4 ? 0.7f + 0.6f * own : 1.0f)), wide = (g.w * s >> 8) * kPx, high = (g.h * s >> 8) * kPx;
        const int y = rowOf(n), out = nearest(open(n)), seen = nearest(255.0f * (0.72f + 0.75f * n > 1.0f ? 1.0f : 0.72f + 0.75f * n) * (left < 0.2f ? left * 5.0f : 1.0f) * (0.3f + 0.7f * back));
        const uint32_t hue = mix(kEmber, mix(acc, kPale, 120), nearest(255.0f * cold)), answer = mix(hue, kNight, 255 - nearest(90.0f * cold)), rim = mix(hue, kNight, 70 + nearest(165.0f * lit)), windows = mix(mix(kEmber, kWhite, nearest(255.0f * cold)), kNight, 45 + nearest(190.0f * lit));
        const int lift = model == CLOUD ? nearest(60.0f * n) + 9 : 0, hang = model == SPRING ? nearest((float)(k & 1 ? 1 : -1) * 21.0f * (1.0f - own) * n) : 0;
        const int side = k & 1;   // from the right, then from the left, and so on into the dark
        const int edge = side ? kMiddle - out : kMiddle + out;
        const int x = side ? edge - wide : edge, top = y - high - lift - hang, flip = side ? 0 : Canvas::kMirror;
        if (lit > 0.3f) glow(x + wide * (side ? 3 : 2) / 5, y - high * 2 / 3 - lift, (335.0f * n + 42.0f) * (0.25f + 0.75f * wash), 115.0f * lit * (0.5f + 0.5f * loud) * (1.0f - 0.3f * n), answer);   // the fog round it takes the light
        if (own > 0.02f && model <= PLATE) cv.figure(x + (side ? -1 : 1) * nearest(66.0f * own * n), top - nearest(24.0f * own * n), g.w, g.h, cast, g.x, g.y, rim, windows, flip, seen * 3 / 7, 0, 0, s);   // one more behind
        cv.figure(x, top, g.w, g.h, cast, g.x, g.y, rim, windows, flip, seen, 0, 0, s);
        if (wash < 1.0f && k < kSlapped) for (int i = 0; i < 4; ++i) {   // count-ok: houses
            const float apart = 55.0f * (1.0f - wash), on = fmaxf(age < 0.0f ? 0.35f : scenes::ringing(f.moves, 60.0f, 60.0f + 0.4f * fall, at + apart * (float)i, frozen), f.turnMs < 900u ? 0.6f : 0.0f);   // (a turn shows them)
            const int hx = x + nearest((float)wide * (0.2f + 0.2f * (float)(side ? 3 - i : i))), hy = y - nearest((float)high * (0.22f + 0.1f * (float)(i & 1))), big = (n > 0.5f ? 4 : n > 0.35f ? 3 : 2) * kPx, a = nearest(255.0f * (0.35f + 0.65f * on) * (1.0f - wash));
            glow(hx, hy, (40.0f + 170.0f * (1.0f - wash)) * (0.4f + n), 230.0f * on * (1.0f - wash), answer);
            cv.fill(hx - big / 2, hy - big / 2, big, big, mix(mix(kEmber, kWhite, nearest(255.0f * cold)), kNight, 80 + nearest(175.0f * on)), a);
        }
        if (model == CLOUD && own > 0.02f) for (int i = 0; i < 3; ++i) {   // count-ok: three stars a cloud
            const int up = nearest(own * (float)(45 + 36 * i) * (0.5f + n)), z = i ? kPx : 2 * kPx;
            if (top - up > 66) cv.fill(x + wide * (i + 1) / 4, top - up, z, z, windows, 230);
        }
        // the fog between this shore and the next: always some; LOW CUT raises it
        const Figure& b = kBanks[k & 1];
        const float drifts = (float)((seenMs + 33u * (uint32_t)k) / 100u * 100u % 6000000u) * 0.001f;   // (ten times a second is enough for fog, not all of it at once, and with its shore's light)
        const float cut = v[6] / 127.0f, mist = floorf(6.0f * lit + 0.5f) / 6.0f;   // (a bank is wide: it takes the light in sixths)
        const int from = nearest((9.0f + 36.0f * mod) * sinf(drifts * (0.08f + 0.2f * mod) + 1.9f * (float)k)), rise = nearest(66.0f * n * cut + 7.0f * turn.spring());
        for (int e = k < 1; e >= 0 && (k < 2 || k == 3 || k == 5); --e) {   // count-ok: the thin of it (near by), then the thick, sliding past each other
            const int bs = 8 * nearest((36.0f * n + 11.0f) * (e ? 1.0f : 0.78f) * (0.8f + 0.5f * cut)), bw = (b.w * bs >> 8) * kPx, bh = (b.h * bs >> 8) * kPx;
            cv.figure(edge + (side ? -70 : 70) - bw / 2 + (e ? from : -from), y + nearest(21.0f * n) - bh - (e ? rise : rise / 2), b.w, b.h, cast, b.x, b.y, mix(answer, fogDim, nearest(180.0f * mist * (0.4f + 0.6f * strong))), mix(answer, mix(kFogTop, fogDim, 60), nearest(180.0f * mist)), side ? Canvas::kMirror : 0, e ? 70 + nearest(60.0f * cut) : 105 + nearest(85.0f * cut), 0, 0, bs);
        }
        if (lit > 0.1f) for (int i = 0; i < glints; ++i) {   // its light comes over the water to you, the further the longer DECAY is
            const int w = nearest((float)wide * (0.44f - 0.026f * (float)i) * (i % 3 == 1 ? 0.55f : 1.0f)) / kPx * kPx, gx = x + wide * (side ? 3 : 2) / 5 - w / 2 + (i % 3 - 1) * nearest(15.0f * n) + (kMiddle - edge) * i / 60;
            cv.fill(gx, y + 2 * kPx + nearest((float)(i * 14) * n) / kPx * kPx, w, n > 0.45f ? 2 * kPx : kPx, i & 1 ? hue : windows, nearest(230.0f * lit) * (glints + 1 - i) / (glints + 2));
        }
    }
    // the rings on their way out: quick at your feet, slower and slower over the far water
    for (int h = 0; h < Moves::kPast && age >= 0.0f; ++h) {
        const float out = (float)f.moves.past[h];
        if (out > 8000.0f || (!frozen && out >= dec)) break;
        const float n = near(out), dim = frozen ? 1.0f : 1.0f - out / dec;
        const int half = nearest(open(n) + 60.0f * n), y = rowOf(n), alpha = nearest(190.0f * dim * (0.3f + 0.7f * n) * (out < 500.0f ? out / 500.0f : 1.0f));   // (it comes up on its way: the rush at your feet is not seen)
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < 2 * half; ++i) { const float u = ((float)i + 0.5f) / (float)half - 1.0f; ys[i] = (int16_t)(y + nearest(18.0f * n * (1.0f - u * u))); }
        cv.curve(kMiddle - half, ys, 2 * half, n > 0.4f ? 2 * kPx : kPx, mix(mix(mix(acc, kPale, 130), kFog, alpha), kNight, out < 300.0f ? nearest(0.85f * out) : 255));
    }
    // you, your lantern and your dog
    const float flare = floorf(6.0f * scenes::ringing(f.moves, 280.0f, 900.0f, 0.0f, frozen) + 0.5f) / 6.0f;
    const int bx = 408, by = 333 + nearest(5.0f * sinf(time * 0.9f) + 3.0f * turn.spring()), lx = bx + 52 * kPx, ly = by + 6 * kPx;
    if (flare > 0.0f) glow(lx, ly, 290.0f, 235.0f * flare, mix(kLamp, acc, 185));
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
    put(kStrokes[nearest(1.5f - 1.5f * cosf(time * 0.8f))], bx + 12 * kPx, by - kPx);
    put(kLantern, bx + 49 * kPx, by);
    put(kHull, bx, by + 18 * kPx);
    if (flare > 0.0f) cv.fill(lx - 6, ly - 6, 12, 15, kWhite, nearest(255.0f * flare));
}

// ---- CHORUS  (tools/art/chorus_sea.py): under the sea. The turtle is the dry sound, and the two copies are two shoals that swim
// after it: DELAY is how deep they go, DEPTH how far they rise and dive, RATE how often, WIDTH how far out of step the two are, FEEDBACK their
// shadows further down, RETURN how plain they are to see. TONE is how far the daylight reaches down, HPF how high the sand lies.
constexpr Figure kFishFig[] = {{8, 4, 14, 8}, {26, 4, 14, 8}}, kTurtle = {4, 22, 64, 44}, kBoatFig = {178, 8, 36, 26};
//
// COMB is sea grass where the shoals were, and as evenly set as its harmonics: `octaves` (NOTE and the key, over C) sets the blades apart, FEEDBACK is
// how tall they stand, and under the middle every other one is gone, as the harmonic is. DEPTH bends them, RATE is how many bends run along the row.
void combGrass(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, float octaves, int bed) {
    constexpr int kPx = scenes::kPx, kStep = 5 * kPx;
    const float apart = 45.0f * exp2f(0.7f * octaves), swum = (float)(f.moves.runMs % 6283u) * 0.002f, spring = 0.1f * scenes::Turn{f.turnMs, f.turnWay}.spring();   // (two waves before it wraps)
    const int most = 72 + 188 * abs(v[3]) / 127, seen = 150 + v[7] * 105 / 127, ran = (int)f.moves.past[0] * 4 / 5;
    const uint32_t tones[2] = {acc, 0xf0d8a8};   // count-ok: left, right
    for (int side = 1; side >= 0; --side)   // count-ok: right, left
        for (int k = 1;; k += v[3] < 0 ? 2 : 1) {
            const float along = apart * (float)k;
            const int x = nearest(along) + side * v[4] / 8;   // count-ok: WIDTH, and how much of it
            if (x > kWidth) break;
            const int lit = 85 * nearest(3.0f * fmaxf(1.0f - fabsf((float)(x - ran + 45)) * (1.0f / 32.0f), 0.0f));   // a hit runs along the row: it comes up in one blade as it leaves the last
            const int tall = most - most * (127 - v[5]) / 160 * x / kWidth;
            const float leans = ((0.03f + 0.0022f * (float)v[1]) * sinf(along * (0.004f + 0.00016f * (float)v[0]) - swum) + spring) / (float)kPx;
            for (int up = 0; up < tall; up += kStep) {
                const int wide = (4 - 3 * up / tall) * kPx, high = tall - up < kStep ? tall - up : kStep;
                cv.fill(x + nearest(leans * (float)up) * kPx - wide / 2, bed - up - high, wide, high, mix(kWhite, mix(tones[side], 0x204048, 90 + 160 * up / tall), up + kStep >= tall ? 90 + lit * 160 / 255 : 2 * up > tall ? lit : 0), side ? seen / 2 : seen);
            }
        }
}
void chorusReef(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, const Backdrop& cast, const float* comb = nullptr, bool over = false) {
    constexpr int kSurface = 102, kDry = 150, kFrom = 316, kSpan = kWidth - kFrom + 42, kFish = 9, kPx = scenes::kPx;
    constexpr float kTurn = 2.0f * scenes::kPi, kShownSec = 2.0f, kLatestMs = 45.0f;
    const float depth = real(FX_CHORUS, v, 1) / 100.0f, late = real(FX_CHORUS, v, 2), fb = real(FX_CHORUS, v, 3) / 100.0f, apart = 0.5f * kTurn * real(FX_CHORUS, v, 4) / 100.0f, back = real(FX_CHORUS, v, 7) / 100.0f, tone = v[5] / 127.0f, rises = 0.4f + 3.4f * v[0] / 127.0f;   // (rises: as many waves as nine fish a side can draw)
    const scenes::Turn turn{f.turnMs, f.turnWay};
    // the daylight: its shafts, and the dark under them
    for (int i = 0; i < kBands; ++i) {
        const int dark = nearest(230.0f * darkIn(v[5], i) * (0.35f + 0.2f * (float)i));
        cv.fill(0, kSurface + 3 + i * 111, kWidth, 111, 0x081420, dark);
    }
    const int reach = nearest(330.0f * tone);
    for (int s = 0; s < 5; ++s)   // count-ok: five shafts
        for (int d = 0; d < reach; d += 15) cv.fill((330 + s * 138 - d * 2 / 5) / kPx * kPx, kSurface + 3 + d, (36 + (s & 1) * 24 + d / 8) / kPx * kPx, reach - d < 15 ? reach - d : 15, 0xd8f4e0, 40 - d / 11);
    const int high = v[6] * 150 / 127;   // HPF
    auto deep = [&](float x, int side, int again) {
        const float low = 150.0f * sqrtf(late * (again ? 1.8f : 1.0f) / kLatestMs), wave = 52.0f * depth * sinf(kTurn * rises * x + (side ? apart : 0.0f));
        const int y = kDry + 60 + nearest(low + wave), bed = 408 - high;
        return y < bed ? y : bed;   // over the sand
    };
    if (comb) combGrass(cv, f, v, acc, *comb, 441 - high);
    else
    {
    const int swum = (int)(f.moves.runMs / 14 % (uint32_t)kSpan);
    const uint32_t tones[2] = {acc, 0xf0d8a8};   // count-ok: left, right
    for (int again = fb > 0.02f ? 1 : 0; again >= 0; --again)
        for (int side = 1; side >= 0; --side) {   // count-ok: left, right
            const int seen = nearest(255.0f * (0.12f + 0.88f * back) * (again ? 0.75f * fb : 1.0f)), size = again ? 190 : 256;
            for (int k = 0; k < kFish; ++k) {
                const bool back = again && over;   // FEEDBACK turned over: the shadows swim the other way
                const int x = (k * kSpan / kFish + side * kSpan / (2 * kFish) + (back ? kSpan - swum : swum)) % kSpan;
                const float u = (float)x / (float)kSpan;
                bool lit = false;   // the hits go across with them
                for (const uint32_t past : f.moves.past) { const float at = (float)past / (kShownSec * 1000.0f); lit |= u < at && u > at - 0.09f; }
                const int y = deep(u, side, again) + nearest(27.0f * turn.spring() * (k & 1 ? 1.0f : -1.0f)) - (lit ? 6 : 0);
                const Figure& g = kFishFig[(swum / 12 + k) & 1];
                cv.figure(kFrom - 42 + x, y - 12, g.w, g.h, cast, g.x, g.y, lit ? kWhite : tones[side], lit ? kWhite : mix(tones[side], kWhite, 120), back ? Canvas::kMirror : 0, lit ? 255 : seen, 0, 0, size);
            }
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
        constexpr struct { uint32_t c; int next; } kSand[] = {{0x585640, 48}, {0x84744c, 9}, {0xb09868, 0}};   // its shade, the sand, its lit edge: as tools/art/chorus_sea.py has them
        for (const auto& s : kSand) {
            cv.columns(0, lo, hi, gColumns.pick, kWidth / kPx, s.c, s.c, kPx);
            for (int i = 0; i < kWidth / kPx; ++i) hi[i] = (int16_t)(lo[i] + s.next);
        }
    }
    // the dry sound, a stroke with each hit, and the boat over it
    const float age = (float)f.moves.quick.ms, stroke = age < 420.0f ? age / 420.0f : 1.0f;
    const int pose = nearest(3.0f * (stroke < 0.3f ? stroke / 0.3f : (1.0f - stroke) / 0.7f)), lift = nearest(18.0f * sinf(scenes::kPi * stroke) + 9.0f * turn.spring());
    constexpr int kTurtleX = 470;
    cv.figure(kTurtleX, kDry - 54 - lift, kTurtle.w, kTurtle.h, cast, kTurtle.x + kTurtle.w * (pose & 1), kTurtle.y + 46 * (pose >> 1),   // (down quickly, and slowly up again)
              acc, mix(acc, kWhite, 120));
    if (age < 700.0f) for (int i = 0; i < 6; ++i) {   // count-ok: its bubbles
        const int y = kDry + 12 - nearest(age * (0.07f + 0.02f * (float)(i % 3))) + i * 5, r = 4 + i % 3 * 2;
        if (y > kSurface + 6) cv.stroke(kTurtleX - 6 - i * 13 + (i * 7 % 5) * 3, y, 2 * r, 2 * r, 2, 0xe0f4ec, false, 200, r);
    }
    cv.figure(686, kSurface + 9 - kBoatFig.h * kPx + nearest(4.0f * turn.spring()), kBoatFig.w, kBoatFig.h, cast, kBoatFig.x, kBoatFig.y, acc, kWhite);
}

}  // namespace

static constexpr core::UnitId kUnits[SLOT_EFFECTS] = {core::unit::FxDelay, core::unit::FxReverb, core::unit::FxChorus};

void drawFxScene(Canvas& cv, const Ui& ui, const UiFrameState& f, int effect) {
    const Backdrop* const cast = views::backdropOf(kUnits[effect] + kCast);
    if (!cast) return;
    int16_t v[kFxValues] = {};
    const int n = effect == SLOT_CHORUS ? kFxParams : kFxValues;
    memcpy(v, fxValues(ui.project().fx, effect, ui.part()), sizeof(int16_t) * (size_t)n);
    ui.easedFx(v, n, effect);
    const uint32_t lane = kPartHex[ui.part()];
    const int bpm = bpmOf(ui.project(), ui.pattern());
    if (effect == SLOT_DELAY) delayLake(cv, bpm, apartMs(f, v, bpm), f, v, lane, *cast);
    else if (effect == SLOT_REVERB) reverbFjord(cv, f, v, lane, *cast);
    else chorusReef(cv, f, v, lane, *cast);
}

// What a lane holds (fx/lane/LaneFx.h), in the same places: `to[i]` is the shared effect's value that its value i shows as, `top[i]` how far that
// one goes at 1000 (ROOM's DECAY ends at 4 s, long before the shared one's FREEZE).
namespace {
constexpr int kNone = -1;
struct Shown { int8_t to[cap::kFxValues]; uint8_t top[cap::kFxValues]; };
constexpr Shown kLaneShown[SLOT_EFFECTS] = {   // count-ok: rows of tests/core/ids/lane_fx.ids: WET, MODEL, then the effect's own
    {{7, kNone, kNone, 2, 3, 6, 5, kFxCharacter, kFxCharacter, kNone, kNone}, {127, 0, 0, 127, 127, 127, 127, 127, 127, 0, 0}},
    {{7, kNone, 0, 1, 2, 3, kFxCharacter, 6, kNone, kNone, kNone}, {127, 0, 127, 66, 127, 51, 127, 127, 0, 0, 0}},
    {{7, kNone, 0, 1, 2, 3, 4, 5, 6, kNone, kNone}, {127, 0, 127, 127, 127, 127, 127, 127, 127, 0, 0}},
};
constexpr int kRoomStays = 34;   // even its shortest DECAY is long enough to be seen
constexpr int kPreDelay = 5, kPreMost = 80, kDelayTime = 2, kDelayModel = 1, kDelayTape = 1, kDelayCrush = 8, kDelaySpread = 9, kDelaySmear = 10, kDiffusion = 8;   // count-ok: places in the same list

float laneEchoMs(const UiFrameState& f, const int16_t* v, int bpm) {   // TIME slides to a click's new length, as the shared one's does
    constexpr float kSlideMs = 200.0f;
    const float to = fx::lane::echoMs(v[kDelayTime], (float)bpm), left = 1.0f - ((float)f.turnMs + 16.0f) / kSlideMs;
    if (f.active != 0 || left <= 0.0f) return to;
    return to + (fx::lane::echoMs(v[kDelayTime] - f.turnWay, (float)bpm) - to) * left * left * (3.0f - 2.0f * left);
}
}  // namespace

void drawLanePlace(Canvas& cv, const Ui& ui, const UiFrameState& f, int effect, const int16_t* own) {
    const Backdrop* const cast = views::backdropOf(kUnits[effect] + kCast);
    if (!cast) return;
    const Shown& s = kLaneShown[effect];
    int16_t v[kFxValues] = {};
    const bool crushes = effect == SLOT_DELAY && own[kDelayModel] > kDelayTape;
    for (int i = 0; i < cap::kFxValues; ++i) {
        if (s.to[i] == kNone || (effect == SLOT_DELAY && s.to[i] == kFxCharacter && (own[kDelayModel] == 0 || (i == kDelayCrush) != crushes))) continue;   // (AGE is TAPE's, CRUSH LORES')
        v[s.to[i]] = (int16_t)(own[i] * s.top[i] / (effect == SLOT_REVERB && i == kPreDelay ? kPreMost : 1000));   // count-ok: a knob's top
    }
    const uint32_t lane = kPartHex[ui.part()];
    const int bpm = bpmOf(ui.project(), ui.pattern());
    if (effect == SLOT_DELAY) {
        v[kFxModel] = own[kDelayModel] == 0 ? DIGITAL : crushes ? LORES : TAPE;
        delayLake(cv, bpm, laneEchoMs(f, own, bpm), f, v, lane, *cast, (float)own[kDelaySpread] * 0.001f, own[kDelayModel] == 0 ? (float)own[kDelaySmear] * 0.001f : 0.0f);
    } else if (effect == SLOT_REVERB) {
        v[kFxModel] = ROOM;
        v[1] = (int16_t)(v[1] + kRoomStays);
        v[7] = (int16_t)(127.0f * sqrtf(sqrtf((float)own[0] * 0.001f)));   // count-ok: WET, as the ear has it: a little is plain already
        v[4] = 127; v[5] = 38;   // count-ok: WIDTH and MOD, the shared one's as it is chosen: a lane's has neither
        reverbFjord(cv, f, v, lane, *cast, 1.0f + 3.0f * fmaxf((float)own[0] * 0.001f - 0.35f, 0.0f), (float)own[kDiffusion] * 0.001f);   // (past the preset's WET the shores are all out of the mist: from there on a hit lights them more)
    } else {
        constexpr int kOwnModel = 1, kOwnNote = 9, kComb = 2;   // count-ok: places in the same list, and one in its MODELs
        const float octaves = (float)(own[kOwnNote] + 10 * ui.project().key) / 120.0f;   // count-ok: tenths of a semitone
        if (own[kOwnModel] == kComb) return chorusReef(cv, f, v, lane, *cast, &octaves);
        const bool over = v[3] < 0;
        v[3] = (int16_t)abs(v[3]);   // (turned over, the shadows are as plain)
        chorusReef(cv, f, v, lane, *cast, nullptr, over);
    }
}

}  // namespace gfx::page
