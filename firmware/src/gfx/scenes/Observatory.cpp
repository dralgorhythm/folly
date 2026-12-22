// FM's scene: a clear night over the desert. In the open sky a moon goes round its planet, pulled in and out as it goes: one thing turning another.
// Its whole way stands there as a flower of light.
//   RATIO     how many petals: a whole number closes the flower, any other weaves it
//   FINE      off that number a little: the second and third time round miss the first
//   INDEX     how deep the petals are
//   FEEDBACK  which way they lean
//   VEL IDX   the pale flower inside is a soft hit's: the rounder, the more a hard one adds
//   IDX DECAY the moon's tail: how long until it goes in a plain circle
//   TUNE      the planet: low is big
//   ATTACK, DECAY, SUSTAIN, RELEASE   the constellation, read from the left, each star's companion going round with its time
//   CHORD     the planets that have risen over the mesas, a note each, the higher the higher
// A hit starts the moon from the top, where it waits when no note sounds, and lights the flower for as long as the index lasts; the planets are lit as
// loud as the note is. A cat on the sand follows the moon. The place and its figures are painted by tools/art/observatory.py.
#include "engines/Fm.h"
#include "gfx/scenes/Envelope.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace f = engines::fm;

constexpr int kX = 390, kY = 246, kGround = 408, kSkyX = 604, kSkyTop = 120, kSkyFoot = 300, kCatX = 213, kCatY = 417;
constexpr float kOrbit = 112.0f, kPull = 62.0f, kRoundMs = 1500.0f, kTurn = 2.0f * kPi;
constexpr int kRounds = 3, kMostDots = 300 * kRounds, kSoftDots = 54, kTail = 12;
constexpr uint32_t kStar = 0xf4ecf4, kSoft = 0x9ca4d4, kNight = 0x18204c;
struct Globe { Figure f; float r; };   // the planet painted in three sizes, and its radius in page pixels
constexpr Globe kGlobes[] = {{{5, 7, 87, 51}, 72.0f}, {{92, 9, 57, 35}, 48.0f}, {{149, 11, 36, 23}, 30.0f}};
constexpr Figure kMoon = {192, 6, 17, 17}, kStars[] = {{216, 6, 13, 13}, {234, 8, 9, 9}}, kCat = {8, 66, 15, 13};
constexpr int kCatStep = 18;   // from one of the cat's looks to the next: ahead, right, up

struct Orbit { float ratio, pull, lean, from; };   // `from`: how far the whole of it is turned, radians

float radius(const Orbit& o, float turn, float pull) {   // `turn`: radians from the top
    const float p = o.ratio * turn;
    return kOrbit + pull * cosf(p + o.lean * cosf(p));
}
void at(const Orbit& o, float turn, float pull, int& x, int& y) {
    const float r = radius(o, turn, pull);
    x = kX + nearest(r * sinf(turn + o.from));
    y = kY - nearest(r * cosf(turn + o.from));
}

// Its way, a dot every two art pixels: once round if that closes it, else three times, each fainter. The first time round lies on top.
void flower(Canvas& cv, const Orbit& o, bool closed, uint32_t lane) {
    float t = closed ? 0.0f : kTurn;
    for (int i = 0; i < kMostDots; ++i) {
        if (t >= kTurn * (float)kRounds) t = 0.0f, closed = true;
        if (closed && t >= kTurn) return;
        const int size = t < kTurn ? 2 * kPx : kPx;
        const uint32_t c = t < kTurn ? lane : mix(lane, kNight, t < 2.0f * kTurn ? 170 : 110);
        int x, y;
        at(o, t, o.pull, x, y);
        cv.fill(x - size / 2, y - size / 2, size, size, c);
        const float r = radius(o, t, o.pull), p = o.ratio * t, slope = o.pull * o.ratio * (1.0f - o.lean * sinf(p)) * sinf(p + o.lean * cosf(p));
        t += 6.0f / sqrtf(r * r + slope * slope);
    }
}

void globe(Canvas& cv, const Backdrop& cast, int x, int y, float r, uint32_t c, uint32_t lit) {
    const Globe& g = r > 50.0f ? kGlobes[0] : r > 31.0f ? kGlobes[1] : kGlobes[2];
    const int size = nearest(256.0f * r / g.r);
    cv.figure(x - (g.f.w * size >> 8) * kPx / 2, y - (g.f.h * size >> 8) * kPx / 2, g.f.w, g.f.h, cast, g.f.x, g.f.y, c, lit, 0, 255, 0, 0, size);
}

void star(Canvas& cv, const Backdrop& cast, int x, int y, float companion, uint32_t lane, uint32_t lit) {
    const Figure& f = kStars[0];
    cv.figure(x - f.w * kPx / 2, y - f.h * kPx / 2, f.w, f.h, cast, f.x, f.y, lane, lit);
    const Figure& s = kStars[1];
    cv.figure(x + nearest(30.0f * cosf(companion)) - 7, y + nearest(30.0f * sinf(companion)) - 7, s.w, s.h, cast, s.x, s.y, lane, lit, 0, 255, 0, 0, 128);
}

}  // namespace

void observatory(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const int16_t* v = in.v;
    const bool on = in.sounding && in.ageMs < 60000u;
    const float age = on ? (float)in.ageMs : 0.0f, idxMs = (float)v[f::IDX_DECAY];
    const Envelope env{v[f::ATTACK], v[f::DECAY], v[f::SUSTAIN], v[f::RELEASE]};
    const float idx = on ? floorf(5.0f * seenFall(age, idxMs) + 0.7f) * 0.2f : 0.0f;   // in fifths: the flower is sent again only at a step
    const float loud = on ? floorf(4.0f * env.at(age) + 0.5f) * 0.25f : 0.0f;
    const Turn turn{in.turnMs, in.turnWay};
    const uint32_t lit = mix(lane, kStar, 110);
    // the flowers: how deep the petals are shrinks with their number, so that many of them stay petals
    const float ratio = f::ratioOf(v[f::RATIO]);
    Orbit o;
    o.ratio = ratio * exp2f((float)v[f::FINE] * (1.0f / 120.0f));
    o.pull = kPull * (float)v[f::INDEX] * 0.001f / (1.0f + 0.1f * ratio);
    o.lean = (float)v[f::FEEDBACK] * 0.0012f;
    o.from = 0.1f * turn.spring();
    const float soft = o.pull * (1.0f - (float)v[f::VEL_IDX] * 0.001f);
    for (int i = 0; i < kSoftDots; ++i) {   // a third in from the hard one's
        const float t = kTurn * (float)i / (float)kSoftDots, r = 0.66f * radius(o, t, soft);
        cv.fill(kX + nearest(r * sinf(t + o.from)) - 2, kY - nearest(r * cosf(t + o.from)) - 2, 2 * kPx, 2 * kPx, kSoft);
    }
    flower(cv, o, v[f::FINE] == 0 && ratio == floorf(ratio), mix(kStar, lane, nearest(150.0f * idx)));
    globe(cv, cast, kX, kY, (54.0f - 32.0f * (float)v[f::TUNE] / 1350.0f) * (1.0f + 0.12f * turn.spring()), mix(lit, lane, nearest(200.0f * loud)), kStar);
    // the moon, with where it has just been behind it
    int mx = 0, my = 0;
    const float behind = 4.0f + 7.0f * root4(idxMs);
    for (int k = kTail; k >= 0; --k) {
        const float then = age - behind * (float)k;
        at(o, kTurn * then / kRoundMs, on && then > 0.0f ? o.pull * expf(-kDb60 * then / idxMs) : o.pull, mx, my);
        const int size = 2 * kPx + (kTail - k) * 9 / kTail;
        if (k) cv.fill(mx - size / 2, my - size / 2, size, size, mix(kStar, lane, 230 - 17 * k), 255 - 14 * k);
    }
    cv.figure(mx - 25, my - 25, kMoon.w, kMoon.h, cast, kMoon.x, kMoon.y, lane, lit);
    // the constellation: up to the top, down to SUSTAIN, along it, and out
    {
        const EnvelopeLine sky(env, kSkyX, kSkyTop, kSkyFoot, 8.2f, 24);
        sky.draw(cv, kPx, mix(lane, kNight, 190));
        for (int k = 0; k < 3; ++k) star(cv, cast, sky.x[k == 2 ? 4 : k + 1], sky.y[k == 2 ? 4 : k + 1], 4.0f * scenes::turns(sky.ms[k]), lane, kStar);   // count-ok: a star for each time
        const Figure& s = kStars[1];
        for (int k = 0; k < 4; k += 3) cv.figure(sky.x[k] - 13, sky.y[k] - 13, s.w, s.h, cast, s.x, s.y, lane, kStar);   // count-ok: where it starts, and where SUSTAIN ends
        int x, y;
        if (on && sky.head(age, x, y)) round(cv, x, y, 10.0f, 10.0f, kStar);   // where the note is in it
    }
    // the chord, risen over the mesas
    {
        int n = 0;
        const int8_t* semis = f::chordNotes(v[f::CHORD], &n);
        for (int i = 0; i < n; ++i) globe(cv, cast, 636 + 78 * i, kGround - 24 - 4 * semis[i], 22.0f - 0.5f * (float)semis[i], mix(lit, lane, nearest(200.0f * loud)), kStar);
    }
    // the cat, looking where the moon is
    const int look = my < kY - 60 ? 2 : mx > kX ? 1 : 0;
    cv.figure(kCatX, kCatY - kCat.h * 2 * kPx, kCat.w, kCat.h, cast, kCat.x + look * kCatStep, kCat.y, lane, lit, 0, 255, 0, 0, 512);
}

}  // namespace scenes
}  // namespace gfx
