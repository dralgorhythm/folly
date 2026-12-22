// FM's scene: an observatory at night. In the round window a moon goes round its planet, pulled in and out as it goes: one thing turning another.
//   RATIO     how many times the moon is pulled out on its way round: a whole number closes the path, any other weaves it
//   FINE      off that number a little: the path misses itself
//   INDEX     how far it is pulled
//   FEEDBACK  which way the lobes lean
//   VEL IDX   the dotted path is a soft hit's: the rounder, the more a hard one adds
//   IDX DECAY the candle: how long until the moon goes in a plain circle
//   TUNE      the planet: low is big
//   ATTACK, DECAY, SUSTAIN, RELEASE   the constellation in the tall window, read from the left, each star's companion going round with its time
//   CHORD     the planets on the desk, a note each, the higher the higher
// A hit starts the moon from the top; the planets are lit as loud as the note is, the candle as long as the index lasts.
#include "engines/Fm.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace f = engines::fm;

// Where tools/art/observatory.py paints the round window, the tall one's foot and the desk, in page pixels.
constexpr int kX = 290, kY = 260, kDesk = 411, kSkyX = 546, kSkyTop = 138, kSkyFoot = 258;
constexpr float kOrbit = 90.0f, kPull = 50.0f, kRoundMs = 1500.0f, kTurn = 2.0f * kPi;
constexpr int kMostDots = 460, kSoftDots = 64, kTail = 5;
constexpr uint32_t kStar = 0xd8dcf0, kDim = 0x5a6a9c, kSoft = 0xa4b0dc, kNight = 0x101830, kBrass = 0xb08a48, kBrassDark = 0x4a3420, kWax = 0xe8dcc0, kFlame = 0xffc860;

struct Orbit { float ratio, pull, lean; };

float radius(const Orbit& o, float turn, float pull) {   // `turn`: radians from the top
    const float p = o.ratio * turn;
    return kOrbit + pull * cosf(p + o.lean * cosf(p));
}
void at(const Orbit& o, float turn, float pull, int& x, int& y) {
    const float r = radius(o, turn, pull);
    x = kX + nearest(r * sinf(turn));
    y = kY - nearest(r * cosf(turn));
}

void star(Canvas& cv, int x, int y, float companion, uint32_t c) {
    cv.fill(x - 1, y - 7, kPx, 15, c);
    cv.fill(x - 7, y - 1, 15, kPx, c);
    cv.fill(x - 4, y - 4, 9, 9, c);
    cv.fill(x + nearest(13.0f * cosf(companion)) - 1, y + nearest(13.0f * sinf(companion)) - 1, kPx, kPx, kStar);
}

void planet(Canvas& cv, int x, int y, float r, uint32_t lane, float loud) {
    const uint32_t c = mix(mix(lane, kStar, 170), lane, nearest(255.0f * loud));
    round(cv, x, y, r, r, mix(c, kNight, 140));
    round(cv, x - nearest(r * 0.12f), y - nearest(r * 0.12f), r * 0.86f, r * 0.86f, c);
    round(cv, x - nearest(r * 0.35f), y - nearest(r * 0.4f), r * 0.34f, r * 0.26f, mix(c, kStar, 140));
}

}  // namespace

void observatory(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    const int16_t* v = in.v;
    const bool on = in.playing && in.ageMs < 60000u;
    const float age = on ? (float)in.ageMs : 0.0f;
    const float attack = (float)v[f::ATTACK], decay = (float)v[f::DECAY], sustain = (float)v[f::SUSTAIN] * 0.001f, release = (float)v[f::RELEASE];
    const float idx = on ? expf(-kDb60 * age / (float)v[f::IDX_DECAY]) : 0.0f;   // how much of the index is left
    const float loud = !on ? 0.0f : age < attack ? age / attack : sustain + (1.0f - sustain) * expf(-kDb60 * (age - attack) / decay);
    // the paths: how far it is pulled shrinks with the ratio, so that many lobes stay lobes
    const float ratio = f::ratioOf(v[f::RATIO]);
    Orbit o;
    o.ratio = ratio * exp2f((float)v[f::FINE] * (1.0f / 120.0f));
    o.pull = kPull * (float)v[f::INDEX] * 0.001f / (1.0f + 0.2f * ratio);
    o.lean = (float)v[f::FEEDBACK] * 0.0012f;
    const float soft = o.pull * (1.0f - (float)v[f::VEL_IDX] * 0.001f);
    for (int i = 0; i < kSoftDots; ++i) {
        int x, y;
        at(o, kTurn * (float)i / (float)kSoftDots, soft, x, y);
        cv.fill(x - 1, y - 1, kPx, kPx, kSoft);
    }
    const bool closed = v[f::FINE] == 0 && ratio == floorf(ratio);
    const float turns = closed ? kTurn : 2.0f * kTurn;
    const uint32_t path = mix(lane, kNight, 200), second = mix(lane, kNight, 120);
    float t = 0.0f;
    for (int i = 0; i < kMostDots && t < turns; ++i) {   // a dot every art pixel of the way
        const float r = radius(o, t, o.pull), slope = o.pull * o.ratio * (1.0f + o.lean) * sinf(o.ratio * t);
        cv.fill(kX + nearest(r * sinf(t)) - 1, kY - nearest(r * cosf(t)) - 1, kPx, kPx, t < kTurn ? path : second);
        t += 3.6f / sqrtf(r * r + slope * slope);
    }
    planet(cv, kX, kY, 42.0f - 32.0f * (float)v[f::TUNE] / 1350.0f, lane, loud);
    // the moon, with where it has just been behind it
    for (int k = on ? kTail : 0; k >= 0; --k) {
        const float then = age - 45.0f * (float)k;
        if (then < 0.0f) continue;
        int x, y;
        at(o, kTurn * then / kRoundMs, on ? o.pull * expf(-kDb60 * then / (float)v[f::IDX_DECAY]) : o.pull, x, y);
        const float r = k == 0 ? 9.0f : 5.0f - 0.6f * (float)k;
        round(cv, x, y, r, r, k == 0 ? mix(lane, kStar, 110) : mix(lane, kNight, 200 - 25 * k));
    }
    // the constellation: up to the top, down to SUSTAIN, along it, and out
    {
        const int x[] = {kSkyX, kSkyX + 9 + nearest(10.5f * root4(attack)), 0, 0, 0};
        int px[5] = {x[0], x[1]}, py[5] = {kSkyFoot, kSkyTop, 0, 0, kSkyFoot};   // count-ok: the envelope's five corners
        px[2] = px[1] + 12 + nearest(10.5f * root4(decay));
        py[2] = py[3] = kSkyFoot - nearest(sustain * (float)(kSkyFoot - kSkyTop - 6));
        px[3] = px[2] + 36;
        px[4] = px[3] + 12 + nearest(10.5f * root4(release));
        int16_t ys[kWidth];
        int n = 0;
        for (int s = 0; s < 4; ++s)   // count-ok: the lines between the five
            for (; px[0] + n < px[s + 1]; ++n) ys[n] = (int16_t)(py[s] + (py[s + 1] - py[s]) * (px[0] + n - px[s]) / (px[s + 1] - px[s]));
        cv.curve(px[0], ys, n, 2, kDim);
        const uint32_t c = mix(lane, kStar, 190);
        star(cv, px[1], py[1], attack * 0.006f, c);
        star(cv, px[2], py[2], decay * 0.004f, c);
        star(cv, px[4], py[4], release * 0.004f, c);
        cv.fill(px[0] - 3, py[0] - 3, 6, 6, c);
        cv.fill(px[3] - 3, py[3] - 3, 6, 6, c);
        if (on) {   // where the note is in it
            const float u = age < attack ? age / attack : 1.0f + (age - attack) / decay;
            if (u < 2.0f) {
                const int s = u < 1.0f ? 0 : 1, mx = px[s] + nearest((u - (float)s) * (float)(px[s + 1] - px[s]));
                round(cv, mx, ys[mx - px[0] < n ? mx - px[0] : n - 1], 8.0f, 8.0f, mix(lane, kStar, 110));
            }
        }
    }
    // the candle
    {
        const float ms = (float)v[f::IDX_DECAY];
        const int x = 486, h = 9 + nearest(9.0f * root4(ms)), top = kDesk - 6 - h;
        cv.fill(x - 15, kDesk - 6, 33, 6, kBrass);
        cv.fill(x - 6, top, 15, h, kWax);
        cv.fill(x + 6, top, kPx, h, 0xa89878);
        cv.fill(x, top - 6, kPx, 6, kBrassDark);
        const int lean = nearest(9.0f * sinf(ms * 0.004f)), rise = nearest(6.0f * cosf(ms * 0.004f));   // its smoke, wound on by a longer time
        cv.fill(x + lean / 2, top - 27, kPx, 9, kDim);
        cv.fill(x + lean, top - 39 + rise, kPx, 9, kDim);
        const float r = 4.0f + 5.0f * idx;
        round(cv, x + 1, top - 9, r * 0.7f, r, mix(kFlame, kBrassDark, 90 + nearest(165.0f * idx)));
    }
    // the chord
    {
        int n = 0;
        const int8_t* semis = f::chordNotes(v[f::CHORD], &n);
        cv.fill(552, kDesk - 6, 66 * n - 24, 6, kBrass);
        for (int i = 0; i < n; ++i) {
            const int x = 573 + 66 * i, y = kDesk - 36 - 3 * semis[i];
            cv.fill(x - 1, y, kPx, kDesk - y - 6, kBrass);
            planet(cv, x, y, 16.0f - 0.36f * (float)semis[i], lane, loud);
        }
    }
}

}  // namespace scenes
}  // namespace gfx
