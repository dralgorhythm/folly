#include <string.h>

#include "gfx/SheetRoom.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// STUTTER's place. The record is a sheet worked out for each picture: it remembers which beat was under the needle at
// each of its kPlaces, and how loud each sixteenth of the last four bars was; the rest follows from the knobs now.
namespace gfx::scenes {
namespace {

// round the record; four bars, the longest EVERY; its sixteenths
constexpr int kPlaces = 256, kBeats = 16, kSteps = 4 * kBeats, kLamps = 8;
// half its width and its height, art pixels, as painted (tools/art/orchard.py)
constexpr float kAcross = 84.0f, kDown = 31.0f;
// the sheet's first row is its keys'
constexpr int kSheetW = 168, kThick = 4, kHigh = 63 + kThick, kSheetH = 1 + kHigh, kLeft = 146 - kSheetW / 2,
              kTop = 110 - 31;
// of its radius: the label's edge, where petals begin, where the longest ends
constexpr float kLabel = 0.36f, kFirst = 0.40f, kLast = 0.93f;
constexpr struct {
    uint8_t x, y;
} kLampAt[kLamps] = {{14, 50}, {42, 58}, {70, 63}, {98, 66}, {126, 66}, {154, 64}, {181, 59}, {207, 51}};
constexpr Figure kHorn = {12, 7, 57, 73}, kLight[] = {{89, 6, 43, 39}, {141, 11, 31, 29}, {193, 17, 19, 17}},
                 kLamp = {245, 14, 11, 13}, kHalo = {272, 7, 27, 27}, kArm = {4, 80, 45, 25},
                 kPaw[] = {{60, 93, 96, 41}, {160, 93, 96, 41}}, kShade = {63, 138, 93, 42};
constexpr int kMouthX = 262, kMouthY = 66;
// how far the paw waits from the rim, and how much further without LUCK; the most a picture moves, art pixels
constexpr float kAway = 24.0f, kDoubts = 34.0f, kFollowed = 4.0f;

enum Ink : uint8_t {
    CLEAR,
    NOW,
    NOW_EDGE,
    NOW_IN,
    UNDER,
    DISC,
    GROOVE,
    RIM,
    SHEEN,
    PAPER,
    PRINT,
    HELD,
    HELD_EDGE,
    OPEN,
    OPEN_EDGE,
    OPEN_IN,
    kInks
};
static_assert(kInks == kBackdropColours, "the record's sheet has a colour for each");

struct State {
    uint16_t beat[kPlaces];   // which beat lies here, 1/256 of one
    uint8_t held[kPlaces];   // 0..255: how much of it is a catch's
    uint8_t loud[kSteps];   // 0..255, a sixteenth each
    float lamp[kLamps];
    float turned, nudge, perTurn, pace;   // turns, turns still to go by hand, beats a turn, turns a ms
    float at, share, size, length, fade, tone, wet, luck, away, glow, lit, mouth;
    int32_t speed, step, caught;   // the sixteenth being heard, and which of EVERY's rounds the last catch was in
    uint32_t ms;
};
static_assert(sizeof(State) <= sizeof(PictureVoice), "it lives in the pages' scratch, as gfx/Heard.h does");
State& gState = reinterpret_cast<State&>(gPictureVoice);
Backdrop gRecord;
// gInks: a colour each, and which petal it is
SheetRoom gSheet((size_t)kSheetW* kSheetH / 2), gInks(2 * (size_t)kSheetW * kHigh);

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float wrapped(float v, float round) { return v - round * floorf(v / round); }
// Turns, 0..1, clockwise from the right
float turnOf(float x, float y) {
    const float ax = fabsf(x), ay = fabsf(y), q = ay > ax ? ax / ay : ay / fmaxf(ax, 1e-6f),
                a = q * (0.1590f - 0.0341f * q * q + 0.0001f * q);
    const float r = ay > ax ? 0.25f - a : a, h = x < 0.0f ? 0.5f - r : r;
    return y < 0.0f ? 1.0f - h : h;
}
// A petal, `u` 0..1 across it: opens quickly, closes slowly
float petal(float u, bool back) {
    const float p = back ? 1.0f - u : u;
    return sqrtf(fmaxf(sinf(kPi * p * (1.6f - 0.6f * p)), 0.0f));
}
float rateOf(int speed, float share) {
    switch (speed) {
        case 1: return 0.5f;
        case 2: return -1.0f;
        case 3: return 1.0f - 0.5f * share;
        case 4: return 0.5f + 0.5f * share;
        default: return 1.0f;
    }
}

// `tops`: how long the petals are at each place; `which`: whose place it is (1..). Played, a petal an eighth; in a
// catch, one a slice. `sunk`: steps of colour FADE has taken, 0..2.
void petals(const State& s, const Stutter& to, float tops[kPlaces + 1], uint8_t which[kPlaces], uint8_t sunk[kPlaces]) {
    uint8_t most[kBeats] = {};
    int loudest = 110;   // a quiet lane's petals are as long as a loud one's
    for (const uint8_t l : s.loud) loudest = l > loudest ? l : loudest;
    const float whole = 1.0f / (float)loudest;
    const int rounds = (int)((float)kBeats / to.every);
    for (int i = 0; i < kSteps; ++i) {
        const float b = 0.25f * (float)i, in = b - to.every * floorf(b / to.every) - (to.every - s.length);
        uint8_t& m = most[(int)(b / to.every) % rounds];
        if (in >= -0.01f && s.loud[i] > m) m = s.loud[i];
    }
    // quicker than four pictures would be a comb
    const float slice = s.size * 60000.0f / to.bpm, deep = 0.22f + 0.78f * unit((slice - 90.0f) * (1.0f / 45.0f));
    for (int i = 0; i < kPlaces; ++i) {
        const float b = (float)s.beat[i] * (1.0f / 256.0f), two = 2.0f * b;
        const int eighth = (int)two, first = 2 * eighth % kSteps,
                  loud = s.loud[first] > s.loud[first + 1] ? s.loud[first] : s.loud[first + 1];
        const float open = (float)loud * whole * petal(two - (float)eighth, false);
        which[i] = (uint8_t)(1 + eighth);
        sunk[i] = 0;
        float top = open;
        if (s.held[i]) {
            const float round = floorf(b / to.every), in = fmaxf(b - to.every * round - (to.every - s.length), 0.0f),
                        k = floorf(in / s.size + 1e-3f), u = unit(in / s.size - k);
            const float left = expf(k * logf(1.0f - 0.65f * s.fade));
            sunk[i] = left > 0.7f ? 0 : left > 0.35f ? 1 : 2;
            // a silent one leaves a stub
            const float again = fmaxf(fmaxf((float)most[(int)round % rounds] * whole, 0.35f) * left, 0.16f) *
                (1.0f - deep * (1.0f - petal(u, to.speed == 2)));   // BACK
            if (s.held[i] > 127) which[i] = (uint8_t)(64 + (int)k % 128);
            top += (again - open) * (float)s.held[i] * (1.0f / 255.0f);
        }
        tops[i] = kFirst + (kLast - kFirst) * top;
    }
    tops[kPlaces] = tops[0];
}

void press(const State& s, const Stutter& to, uint8_t* px) {
    float tops[kPlaces + 1];
    uint8_t which[kPlaces], sunk[kPlaces];
    petals(s, to, tops, which, sunk);
    const float from = wrapped(s.turned, 1.0f);
    uint8_t* const inks = gInks.px();
    uint8_t* const own = inks + kSheetW * kHigh;
    memset(inks, CLEAR, 2 * (size_t)kSheetW * kHigh);
    for (int y = 0; y < kHigh; ++y)
        for (int x = 0; x < kSheetW; ++x) {
            const float u = ((float)x + 0.5f) * (1.0f / kAcross) - 1.0f,
                        v = ((float)y + 0.5f) * (1.0f / (kDown + 0.5f)) - 1.0f, far2 = u * u + v * v;
            uint8_t& ink = inks[y * kSheetW + x];
            if (far2 >= 1.0f) {
                const float w = v - (float)kThick * (1.0f / (kDown + 0.5f));
                if (u * u + w * w < 1.0f && v > 0.0f) ink = UNDER;
                continue;
            }
            const float d = sqrtf(far2), a = turnOf(u, v);
            if (d < kLabel) {
                const float q = wrapped(a - from, 0.5f);
                ink = d < 0.045f ? UNDER : d > 0.325f ? PRINT : d > 0.11f && d < 0.28f && q < 0.10f ? PRINT : PAPER;
                continue;
            }
            const float at = wrapped(from - a, 1.0f) * (float)kPlaces;
            const int i = (int)at & (kPlaces - 1);
            const float top = tops[i] + (at - floorf(at)) * (tops[i + 1] - tops[i]),
                        shine = fabsf(wrapped(a - 0.147f + 0.25f, 0.5f) - 0.25f);
            const bool held = s.held[i] > 127,
                       now = held && (int)((float)s.beat[i] * (1.0f / 256.0f) / to.every) == s.caught;
            if (d > kFirst && d < top)
                own[y * kSheetW + x] = which[i],
                                  ink = sunk[i] > 1 || d < fminf(kFirst + 0.35f * (top - kFirst), 0.52f)
                    ? (now ? NOW_IN : OPEN_IN)
                    : !sunk[i] && d > kFirst + 0.70f * (top - kFirst) ? (now        ? NOW_EDGE
                                                                             : held ? HELD_EDGE
                                                                                    : OPEN_EDGE)
                    : now                                             ? NOW
                    : held                                            ? HELD
                                                                      : OPEN;
            // a strip of tape round the edge where a catch is
            else if (d > 0.955f) ink = held ? (now ? NOW : HELD) : RIM;
            else ink = shine < 0.010f ? SHEEN : shine < 0.020f || (int)(d * 22.0f) % 3 == 0 ? GROOVE : DISC;
        }
    // Each petal one solid shape: gaps and splinters of a pixel go.
    const int cells = kSheetW * (kHigh - 1);
    for (int i = kSheetW; i < cells; ++i)
        if (!own[i] && inks[i] >= DISC && inks[i] <= SHEEN && inks[i] != RIM && own[i - kSheetW] && own[i + kSheetW])
            own[i] = own[i - kSheetW], inks[i] = inks[i - kSheetW];
    for (int i = kSheetW; i < cells; ++i)
        if (own[i] && !own[i - kSheetW] && !own[i + kSheetW]) own[i] = 0, inks[i] = DISC;
    memset(px, 0, (size_t)kSheetW * kSheetH / 2);
    for (int i = 0; i < kSheetW * kHigh; ++i) px[(i + kSheetW) >> 1] |= (uint8_t)(inks[i] << ((i & 1) * 4));
    px[0] = CLEAR | NOW << 4;   // the keys (gfx/Cast.h): see-through, and the three a figure is given
    px[1] = NOW_EDGE | NOW_IN << 4;
}

}   // namespace

void orchard(Canvas& cv, const Backdrop* cast, uint32_t key, uint32_t lane, uint32_t nowMs, const Stutter& to) {
    State& s = gState;
    uint8_t* const sheet = gSheet.px();
    const bool opened = gWaves.key != key;
    const float slow = to.bpm > 112.0f ? 16.0f : 8.0f;   // beats a turn: no more than the eye follows
    if (opened) {
        gWaves.key = key;
        memset(&s, 0, sizeof s);
        s.perTurn = slow;
        s.at = to.beat;
        s.speed = to.speed;
        s.away = kAway + kDoubts * (1.0f - to.luck);
        s.luck = to.luck;
        s.caught = -1;
        for (int i = 0; i < kSteps; ++i) s.loud[i] = (uint8_t)(i % 4 ? 60 + 20 * (i % 3) : 150);
        // place 0 is under the needle
        for (int i = 0; i < kPlaces; ++i)
            s.beat[i] =
                (uint16_t)(256.0f * wrapped(to.beat - s.perTurn * (1.0f - (float)i / (float)kPlaces), (float)kBeats));
    }
    const float ms = opened ? 33.0f : (float)(nowMs - s.ms < 200u ? nowMs - s.ms : 200u), frames = ms * 0.03f;
    s.ms = nowMs;
    const auto part = [&](float left) { return opened ? 1.0f : 1.0f - powf(left, frames); };
    const auto go = [&](float& v, float where, float left) { v += (where - v) * part(left); };
    go(s.size, to.size, 0.6f);
    go(s.length, to.length, 0.6f);
    go(s.fade, to.fade, 0.6f);
    go(s.tone, unit(log2f(fmaxf(to.corner, 300.0f) * (1.0f / 300.0f)) * (1.0f / 6.06f)), 0.6f);
    go(s.wet, to.wet, 0.6f);
    go(s.luck, to.luck, 0.6f);

    // stopped, a catch goes on by itself
    const bool down = to.share > 0.0f;
    float gone = to.playing ? wrapped(to.beat - s.at, (float)kBeats) : 0.0f;
    if (gone > 2.0f) {
        s.at = to.beat;
        gone = 0.0f;
    }   // PLAY, or another place in the song
    if (!to.playing && down && to.share > s.share) gone = (to.share - s.share) * to.length;
    const float was = s.at;
    s.at = wrapped(s.at + gone, (float)kBeats);
    if (!to.playing || (int)(was * 0.25f) != (int)(s.at * 0.25f)) s.perTurn = slow;
    if (s.speed != to.speed) {   // turned by hand, so SPEED is seen in silence
        s.nudge += (float)(to.speed - s.speed) * (1.0f / 16.0f);
        s.speed = to.speed;
    }
    const float most = 0.0085f * frames, hand = fmaxf(-most, fminf(most, s.nudge));
    s.nudge -= hand;
    // the needle writes the beats where it has been, the hand's turn too, or what it skipped would stand there like a
    // comb
    const float turn = hand + gone / s.perTurn * (down ? rateOf(to.speed, to.share) : 1.0f);
    const int over = (int)(fabsf(turn) * (float)kPlaces) + 1;
    for (int i = 0; i <= over && gone > 0.0f; ++i) {
        const float u = (float)i / (float)over, b = wrapped(was + u * gone, (float)kBeats);
        s.beat[(int)(wrapped(s.turned + u * turn, 1.0f) * (float)kPlaces) & (kPlaces - 1)] =
            (uint16_t)((int)(256.0f * b) % (256 * kBeats));
    }
    s.turned += turn;
    if (to.playing) s.pace = turn / ms;
    // a second and a half from its quickest
    else s.pace = fmaxf(fabsf(s.pace) - 1.6e-7f * ms, 0.0f) * (s.pace < 0.0f ? -1.0f : 1.0f), s.turned += s.pace * ms;
    if (gone > 0.0f || to.peakDb > -60.0f) {
        const int step = (int)(4.0f * s.at) % kSteps;
        const float loud = unit((to.peakDb + 40.0f) * (1.0f / 30.0f));
        if (step != s.step) {
            s.step = step;
            if (gone > 0.0f) s.loud[step] = 0;
        }
        const uint8_t l = (uint8_t)(255.0f * loud);
        if (gone > 0.0f && l > s.loud[step]) s.loud[step] = l;
    }
    if (down) s.caught = (int)(s.at / to.every);
    s.share = to.share;
    s.glow = down ? 1.0f : fmaxf(s.glow - ms * (1.0f / 500.0f), 0.0f);
    s.lit = to.turning ? 1.0f : fmaxf(s.lit - ms * (1.0f / 700.0f), 0.0f);
    for (int i = 0; i < kPlaces; ++i) {   // a catch is where the knobs put it now
        const float b = (float)s.beat[i] * (1.0f / 256.0f), in = b - to.every * floorf(b / to.every);
        const int want = in >= to.every - s.length - 0.01f ? 255 : 0, step = opened ? 255 : nearest(70.0f * frames);
        s.held[i] = (uint8_t)(want > s.held[i] ? (s.held[i] + step < 255 ? s.held[i] + step : 255)
                                               : (s.held[i] - step > want ? s.held[i] - step : want));
    }

    static constexpr uint32_t kPaperOf[] = {0xffc46c, 0xffa460, 0xfad68c};
    const auto stands = [&](const Figure& f, float x, float y, uint32_t c, uint32_t lit, int alpha = 255) {
        if (cast) cv.figure(nearest(x * kPx), nearest(y * kPx), f.w, f.h, *cast, f.x, f.y, c, lit, 0, alpha);
    };
    for (int i = 0; i < kLamps; ++i) {
        const float on = down && to.share * (float)kLamps >= (float)i ? 1.0f : 0.0f;
        s.lamp[i] += (on - s.lamp[i]) * part(on > s.lamp[i] ? 0.35f : 0.8f);
        // in eighths: one at rest is not sent again
        const int light = nearest(8.0f * s.lamp[i]) * 32 - (s.lamp[i] > 0.9f);
        if (light <= 0) continue;
        const uint32_t c = kPaperOf[i % 3];
        stands(kHalo, (float)kLampAt[i].x - 13.0f, (float)kLampAt[i].y - 13.0f, c, c, light * 38 / 255);
        stands(kLamp, (float)kLampAt[i].x - 5.0f, (float)kLampAt[i].y - 6.0f, c, 0xfff4d0, light > 255 ? 255 : light);
    }
    const uint32_t light = mix(0xfff6e0, 0xf09838, nearest(255.0f * s.tone));
    stands(kHorn, (float)(kMouthX - 28), (float)(kMouthY - 28), 0, 0);
    const float loud = unit((to.peakDb + 40.0f) * (1.0f / 30.0f));
    s.mouth += (loud - s.mouth) * part(loud > s.mouth ? 0.2f : 0.75f);
    for (int i = 0; i < 3; ++i) {
        const int bright = nearest(6.0f * unit(1.6f * s.mouth - 0.3f * (float)(2 - i))) * 16;   // in sixths
        if (bright)
            stands(kLight[i], (float)kMouthX - 0.5f * (float)kLight[i].w, (float)kMouthY - 0.5f * (float)kLight[i].h,
                   light, light, bright);
    }

    press(s, to, sheet);
    Backdrop& r = gRecord;
    r.px = sheet;
    r.w = kSheetW;
    r.h = kSheetH;
    r.art = kPx;
    const uint32_t plain = mix(lane, 0x1e2234, 128), edge = mix(lane, 0x5c5c6c, 128);
    const float now = fmaxf(s.glow, s.lit) * s.wet, held = s.lit * s.wet;
    // in eighths
    const auto bright = [](uint32_t to_, uint32_t from, float q) {
        return mix(to_, from, nearest(8.0f * q) * 255 / 8);
    };
    // white tips would be a saw
    const uint32_t shine = mix(mix(0xfffae2, lane, 140), 0xd67038, nearest(255.0f * s.tone));
    const uint32_t inks[kInks] = {0,
                                  0,
                                  0,
                                  0,
                                  0x0e0c12,
                                  0x1a1a24,
                                  0x242430,
                                  0x42424e,
                                  0x34364a,
                                  0xd6c496,
                                  0x964634,
                                  bright(lane, plain, held),
                                  bright(shine, edge, held),
                                  plain,
                                  bright(shine, edge, held),
                                  mix(plain, 0x1a1a24, 150)};
    r.live = true;
    ++r.hash;   // another picture
    for (int i = 0; i < kInks; ++i) r.pal[i] = rgb565(inks[i]);
    cv.figure(kLeft * kPx, kTop * kPx, kSheetW, kHigh, r, 0, 1, bright(lane, plain, now), bright(shine, edge, now));
    stands(kArm, 198.0f, 94.0f, 0, 0);

    // Tiny's paw is there in time for the next catch
    const float until = to.playing ? wrapped(to.every - to.length - s.at, to.every) * 60000.0f / to.bpm : 1e6f;
    const float rests = kAway + kDoubts * (1.0f - s.luck), reach = fminf(kFollowed * frames, kAway);
    // a catch that will not come off: it gets half way
    const bool comes = down || until < 1.1f * rests / kFollowed * 33.4f, doubts = comes && !down && to.fails;
    s.away = comes       ? fmaxf(s.away - reach, fminf(doubts ? 0.5f * rests : 0.0f, s.away))
        : s.away > rests ? fmaxf(s.away - reach, rests)
                         : fminf(s.away + 0.6f * reach, rests);
    const float q = fminf(s.away / kAway, 1.0f);
    const float x = 226.0f + s.away, y = 112.0f + 4.0f * q, lifted = 9.0f * sinf(kPi * s.away / rests);
    stands(kShade, x + 2.0f, y + 3.0f + 3.0f * q + 0.4f * lifted, 0x0a0810, 0, 130);
    stands(kPaw[s.away < 1.0f], x, y - lifted, 0, 0);
}

}   // namespace gfx::scenes
