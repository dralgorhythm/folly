// BOW's scene: a grasshopper on a mushroom, down in the grass at the end of the day. What it holds is what drives the string: a fiddle and its bow, a
// reed pipe, a flute. The sound is a line as wide as the page: the string that swings, or the breath that leaves the pipe.
//   HAND      what it plays
//   PRESS     how hard it leans on it: from the hip, the fiddle's neck dipping, the string gives under the bow, the wave grows from round to sharp, and its eyes open
//   PLACE     where along the string the bow crosses, or where the pipe is held
//   BRIGHT    the low sun behind it, from an ember to all the sky it has
//   AIR       the dust off the hair, the breath beside the pipe
//   VIBRATO   how far its feelers wave, SPEED how closely
//   GLIDE     the mark the finger leaves on the neck, or a ring of breath round the pipe
//   VEL PRESS how wide the bow's hair spreads, wider on each hit; on a pipe, its throat swells and its cheek glows
//   TUNE      where the finger stops the string, how long the pipe's waves are
//   SIZE      from a violin to a double bass; BODY from pale wood to deep red, and the gleam on it
//   ATTACK, DECAY, SUSTAIN, RELEASE  the hill on the right, a midge round each of the times, and the snail that rests on it
// The bow plays the notes: each turns it round (Moves::stroke), and it rests in a rest. On a pipe two hands take turns to lift.
// The place and its figures: tools/art/grasshopper.py.
#include "engines/Bow.h"

#if DBOY_BOW

#include "gfx/WaveScratch.h"
#include "gfx/scenes/Envelope.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace bw = engines::bow;

// Where tools/art/grasshopper.py paints the mushroom and the meadow's edge, in page pixels, and its figures.
constexpr int kLine = 201, kNeckX = 318, kSunX = 640, kSunY = 270, kMeadow = 381, kFoot = 432, kHillX = 486, kHillTop = 339, kLips = 24;
constexpr uint32_t kGut = 0xf8f0dc, kInk = 0x181420, kHill = 0x24483c, kHillLit = 0x4c7a48;
constexpr Figure kBody = {0, 1, 88, 72}, kTorso = {0, 75, 40, 62}, kLegs = {200, 117, 74, 62}, kHeads[] = {{180, 1, 40, 36}, {142, 118, 40, 36}, {264, 1, 40, 36}, {222, 1, 40, 36}};
constexpr Figure kFiddle = {90, 1, 88, 48}, kScroll = {90, 52, 20, 18}, kBow = {112, 52, 26, 76}, kPipes[] = {{142, 52, 124, 28}, {142, 84, 124, 12}}, kSnail = {142, 100, 26, 16}, kClaw = {172, 100, 12, 12};
constexpr int kMotes = 12;

// (each of these is called from many places, and the scene must stay small: noinline)
// `part`, 0..1, of the way from b to a
__attribute__((noinline)) uint32_t blend(uint32_t a, uint32_t b, float part) { return mix(a, b, nearest(255.0f * part)); }

__attribute__((noinline)) void draw(Canvas& cv, const Backdrop& cast, const Figure& f, int x, int y, uint32_t c, uint32_t lit, int size = 256, int alpha = 255) {
    cv.figure(x, y, f.w, f.h, cast, f.x, f.y, c, lit, 0, alpha, 0, 0, size);
}
// The glow round the sun, from radius `in` out to `out`: only what shows of it, for a whole disc under the sun would cost as much as the sun.
void glow(Canvas& cv, float in, float out, uint32_t c) {
    constexpr int kHalf = 72;   // art pixels
    static const uint8_t pick[2 * kHalf] = {};
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    const int half = nearest(out) / kPx + 1 < kHalf ? nearest(out) / kPx + 1 : kHalf;
    auto tall = [](float r, float x) { return x < r ? nearest(sqrtf(r * r - x * x)) : 0; };
    for (int side = -1; side < 2; side += 2) {   // count-ok: over it, under it
        for (int i = 0; i < 2 * half; ++i) {
            const float x = fabsf((float)(kPx * (i - half)) + 1.5f);
            const int a = kSunY + side * tall(out, x), b = kSunY + side * (tall(in, x) - kPx);
            lo[i] = (int16_t)(a < b ? a : b);
            hi[i] = (int16_t)(a < b ? b : a);
        }
        cv.columns(kSunX - kPx * half, lo, hi, pick, 2 * half, c, c, kPx);
    }
}
// A long thing held at its left end, drawn in slices, each lower than the last by `dip` px a px.
__attribute__((noinline)) void dipped(Canvas& cv, const Backdrop& cast, const Figure& f, int x, int y, float dip, uint32_t c, uint32_t lit, int size) {
    constexpr int kSlice = 8;
    for (int k = 0; k < f.w; k += kSlice) {
        const int at = k * kPx * size / 256, w = f.w - k < kSlice + 1 ? f.w - k : kSlice + 1;
        draw(cv, cast, {(int16_t)(f.x + k), f.y, (int16_t)w, f.h}, x + at, y + nearest(dip * (float)at), c, lit, size);
    }
}
// A straight line that goes down with it.
__attribute__((noinline)) void ruled(Canvas& cv, int x, int y, int n, float dip, int thick, uint32_t c) {
    int16_t* const ys = gColumns.a;
    for (int i = 0; i < n; ++i) ys[i] = (int16_t)(y + nearest(dip * (float)(i / kPx * kPx)));
    cv.curve(x, ys, n, thick, c);
}
// An arm: from the shoulder down to its elbow, and on, thinner, to what it holds.
struct Point { int x, y; };
constexpr uint32_t kNear[] = {0x1c3c28, 0x78a444}, kFar[] = {0x183424, 0x467c34};
__attribute__((noinline)) void arm(Canvas& cv, Point from, Point elbow, Point to, const uint32_t (&c)[2]) {
    int16_t* const ys = gColumns.a;
    const int n = to.x - from.x, bend = elbow.x - from.x;
    if (bend < kPx || n - bend < kPx) return;
    for (int i = 0; i < n; ++i) {
        const int x = i / kPx * kPx;
        ys[i] = (int16_t)(x < bend ? from.y + (elbow.y - from.y) * x / bend : elbow.y + (to.y - elbow.y) * (x - bend) / (n - bend));
    }
    for (int k = 0; k < 2; ++k) {   // count-ok: its edge, itself
        cv.curve(from.x, ys, bend + 1, 15 - 6 * k, c[k]);
        cv.curve(elbow.x - 3, ys + bend - 3, n - bend + 3, 12 - 6 * k, c[k]);
    }
}

}  // namespace

void grasshopper(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const int16_t* v = in.v;
    const Moves& m = in.moves;
    const uint32_t ms = m.runMs;
    const Turn turn{in.turnMs, in.turnWay};
    auto part = [&](int p) { return (float)v[p] * 0.001f; };
    // what it plays goes down behind its knee, and the next comes up
    const float gone = in.swap.part(bw::HAND);
    const int hand = gone < 0.5f ? in.swap.was : v[bw::HAND];
    const bool bowed = hand == bw::kBow;
    const float press = part(bw::PRESS), place = part(bw::PLACE), bright = part(bw::BRIGHT), loud = m.heard;
    const int size = 128 + v[bw::SIZE] * 128 / 1000;
    auto sized = [size](int artPx) { return artPx * kPx * size / 256; };
    const uint32_t lit = blend(lane, 0xffffff, 0.55f), pale = hand == bw::kFlute ? 0xf4ecc8 : 0xe4c48c, wood = blend(hand == bw::kFlute ? 0xb48c58 : 0x84261a, pale, part(bw::BODY)), sheen = blend(wood, 0xffe0a8, 0.5f);

    // the sun, down to the meadow's edge, and the ring round it that a note lights
    const uint32_t sun = blend(0xf0a850, 0x9c4038, bright);
    const float r = 30.0f + 141.0f * bright;
    cv.pushClip(0, 0, kWidth, kMeadow);
    const float ring = 8.0f + 12.0f * loud;
    glow(cv, r + ring, r + 2.0f * ring, blend(sun, 0x5c5048, 0.19f));
    glow(cv, r, r + ring, blend(sun, 0x5c5048, 0.47f));
    round(cv, kSunX, kSunY, r, r, sun);
    cv.popClip();

    // the hill
    const Envelope env{v[bw::ATTACK], v[bw::DECAY], v[bw::SUSTAIN], v[bw::RELEASE]};
    const EnvelopeLine hill(env, kHillX, kHillTop, kFoot, 9.0f, 60);
    {
        int16_t* const ys = gColumns.a;
        int n = 0;
        for (int s = 0; s < 4; ++s)   // count-ok: between its five corners, rounded off as a hill is
            for (; hill.x[0] + n < hill.x[s + 1] && hill.x[0] + n < kWidth; ++n) {
                const float u = (float)(hill.x[0] + n - hill.x[s]) / (float)(hill.x[s + 1] - hill.x[s]);
                ys[n] = (int16_t)(hill.y[s] + nearest((float)(hill.y[s + 1] - hill.y[s]) * u * u * (3.0f - 2.0f * u)));
            }
        cv.curve(hill.x[0], ys, n, 2 * kPx, kHillLit, kFoot, kHill, 255);
    }
    draw(cv, cast, kSnail, (hill.x[2] + hill.x[3]) / 2 - 39 + nearest(9.0f * swaying(ms, 9000)), hill.y[2] - 45, lane, lit);
    for (int k = 0; k < 3; ++k) {   // count-ok: the three times
        const int c = k == 2 ? 4 : k + 1;
        const float a = 4.0f * turns(hill.ms[k]) + 1.2f * swaying(ms, 7000, 2.0f * (float)k) + (k == 1 ? 0.007f * (float)v[bw::SUSTAIN] : 0.0f);
        cv.fill(hill.x[c] + nearest(27.0f * cosf(a)) - 6, hill.y[c] - 33 + nearest(18.0f * sinf(a)) - 6, 12, 12, 0xffe8a0, 255, 6);
    }

    const float spring = turn.spring() * (gone < 1.0f || in.swap.ms < 600 ? 0.3f : 1.0f);   // (HAND's change is enough of a move)
    // it leans from the hip on what it plays
    const float lean = -6.0f + 33.0f * press + 9.0f * spring, dips = -3.0f + 18.0f * press + 6.0f * spring;
    const int over = nearest(lean), top = kLine - 90 + nearest(dips);
    const int neckX = kNeckX + over, cy = kLine + nearest(dips) - (bowed ? 0 : kLips) + nearest(150.0f * (gone < 0.5f ? 2.0f * gone : 2.0f - 2.0f * gone));
    const float dip = 0.07f * press;   // the neck of the fiddle goes down with it
    auto dipAt = [dip, neckX](int x) { return nearest(dip * (float)(x - neckX)); };
    // its feelers, behind its head
    for (int k = 0; k < 2; ++k) {   // count-ok: two
        constexpr int kLong = 150;
        int16_t* const ys = gColumns.a;
        const float close = 1.0f + (float)v[bw::SPEED] * 0.011f, sway = 0.6f * swaying(ms, 2600, (float)k);
        for (int i = 0; i < kLong; ++i) {
            const float u = (float)(k ? i / kPx * kPx : kLong - i / kPx * kPx) / (float)kLong;
            ys[i] = (int16_t)(top + 3 - nearest(42.0f * sinf(1.9f * u) + u * (9.0f * sway + 27.0f * part(bw::VIBRATO) * sinf(close * 4.0f * u + 2.0f * sway))));
        }
        cv.curve(over + (k ? 282 : 255 - kLong), ys, kLong, 6, k ? kNear[1] : 0x3c7038);
    }
    draw(cv, cast, kBody, 42, 174, lane, lit);
    constexpr int kSlice = 5, kHip = 55;   // of the torso's rows
    for (int k = 0; k < kTorso.h; k += kSlice) {
        const float up = k < kHip ? (float)(kHip - k) / (float)(kHip - 7) : 0.0f;   // 1 at its neck
        const int h = kTorso.h - k < kSlice + 1 ? kTorso.h - k : kSlice + 1;
        draw(cv, cast, {kTorso.x, (int16_t)(kTorso.y + k), kTorso.w, (int16_t)h}, 165 + nearest(lean * up), 171 + kPx * k + nearest(dips * up), lane, lit);
    }
    draw(cv, cast, kLegs, 90, 180, lane, lit);
    const Point shoulder{252 + nearest(0.7f * lean), 249 + nearest(0.7f * dips)};

    // what it plays, and the line that sounds: from x0, where it is held, to x1
    int x0, x1, at, end;
    if (bowed) {
        const int body = neckX + sized(88);
        end = body + sized(56);
        x0 = neckX + sized(41);
        x1 = end - nearest((float)((end - x0) * (v[bw::TUNE] + 360)) * 0.001f);
        at = x0 + 12 + nearest(place * 0.62f * (float)(end - x0));
        const Point held{x1 + 6, cy + 18 + dipAt(x1)};
        arm(cv, {shoulder.x + 6, shoulder.y}, {(shoulder.x + held.x) / 2, (shoulder.y + held.y) / 2 + 66}, held, kFar);
        ruled(cv, body - 6, cy + dipAt(body - 6), end - body + 9, dip, 2 * sized(3), kInk);
        dipped(cv, cast, kFiddle, neckX, cy - sized(24), dip, wood, sheen, size);
        draw(cv, cast, kScroll, end, cy - sized(9) + dipAt(end), wood, sheen, size);
    } else {
        const Figure& f = kPipes[hand - 1];
        end = neckX + sized(f.w);
        x0 = end;
        x1 = kWidth;
        at = neckX + 48 + nearest(place * (float)(end - neckX - 96));
        const int far = at + 45;
        arm(cv, {shoulder.x + 6, shoulder.y}, {(shoulder.x + far) / 2, cy + 96}, {far, cy + 24 + dipAt(far)}, kFar);
        dipped(cv, cast, f, neckX, cy - sized(f.h) / 2, dip, wood, sheen, size);
    }
    ruled(cv, neckX + 24, cy - (bowed ? sized(15) : 6) + dipAt(neckX + 24), 2 + v[bw::BODY] * 126 / 1000, dip, kPx, blend(0xffe0a8, wood, 0.67f));   // the varnish: the deeper, the more it gleams
    {
        int16_t* const ys = gColumns.a;
        const int n = (bowed ? end : x1) - x0;
        const float give = bowed ? 3.0f + 21.0f * press : 0.0f, wide = (bowed ? 1.5f : 1.0f) * (9.0f + 27.0f * press) * (0.35f + 0.65f * loud);
        const float phase = (float)((ms + 280u) % 1400u) / 700.0f, corner = phase < 1.0f ? phase : 2.0f - phase, tall = (phase < 1.0f ? 4.0f : -4.0f) * corner * (1.0f - corner);
        const float wave = 2.0f * kPi / (150.0f - 0.18f * (float)(v[bw::TUNE] + 360)), run = 2.0f * kPi * (float)(ms % 900u) / 900.0f;
        for (int i = 0; i < n; ++i) {
            const float x = (float)(x0 + i / kPx * kPx);
            float y;
            if (bowed) {   // a bowed string is two straight lines, and the corner between them runs round and round: that is what the bow does to it
                const float u = (x - (float)x0) / (float)(x1 - x0);
                const float sharp = u >= 1.0f ? 0.0f : u < corner ? u / corner : (1.0f - u) / (1.0f - corner);
                y = u >= 1.0f ? 0.0f : wide * tall * (sharp * press + (1.0f - press) * sinf(kPi * u));
                y += give * (x < (float)at ? (x - (float)x0) / (float)(at - x0) : ((float)end - x) / (float)(end - at));
            } else {       // the breath: a flute's is round, a reed's has a flat top
                const float s = sinf(wave * (float)i - run), flat = hand == bw::kReed ? 1.0f + 5.0f * press : 1.0f + press, a = s * flat;
                y = wide * (a > 1.0f ? 1.0f : a < -1.0f ? -1.0f : a) * (i < 90 ? (float)i / 90.0f : 1.0f);
            }
            ys[i] = (int16_t)(cy + dipAt(bowed ? (int)x : end) + nearest(y));
        }
        if (bowed) cv.curve(x0, ys, n, 4 * kPx, 0x5c2c24);   // its dark edge: it crosses the sun
        cv.curve(x0, ys, n, 2 * kPx, bowed ? blend(0xffffff, 0xd8c8a8, loud) : blend(lit, 0x3c6450, 0.65f + 0.35f * loud));
    }
    // the mark of a slide, up to the finger
    const int slid = nearest(42.0f * turns((float)v[bw::GLIDE])), finger = bowed ? x1 : at, on = cy + dipAt(finger);
    if (slid > 0) cv.fill(bowed ? finger - 15 - slid : finger + 66, on + (bowed ? 3 : -3), slid, 2 * kPx, lit, 200);
    const int shakes = nearest(9.0f * part(bw::VIBRATO) * swung(m, Lfo::Sine, 0.01f * (float)v[bw::SPEED]));
    const float give = part(bw::VEL_PRESS), struck = give * ringing(m, 40.0f, 160.0f);
    const float puff = 15.0f + 21.0f * give + 6.0f * struck;   // the harder it blows, the more its throat swells
    if (!bowed) round(cv, 279 + over, top + 78, puff, puff, blend(0xf0e08c, 0xa0bc58, give));
    draw(cv, cast, kHeads[!bowed ? 3 : press > 0.75f ? 2 : press > 0.5f ? 1 : 0], 213 + over, top - 9, lane, lit);
    if (bowed) {
        draw(cv, cast, kClaw, finger - 15 + shakes, on - 9, lane, lit);
        const int row = 38 + nearest(18.0f * m.stroke), bx = at - kPx * 23 + kPx * 15 * row / 73, by = on + dipAt(at) - dipAt(finger) + nearest(3.0f + 21.0f * press) - kPx * row;
        const Point frog{bx + 21, by + 207};
        arm(cv, shoulder, {shoulder.x + (frog.x - shoulder.x) * 9 / 20, (7 * frog.y + 3 * 384) / 10}, frog, kNear);
        draw(cv, cast, kBow, bx, by, lane, lit);
        constexpr int kLocks = 24, kRows = 3;   // the hair: VEL PRESS widens one lock after the other
        for (int k = 0; k < kLocks; ++k)
            cv.fill(bx + kPx * (23 - 15 * k / kLocks), by + kPx * kRows * k, 3 + nearest(6.0f * give + 9.0f * struck + (float)(k * 7 % kLocks) / (float)kLocks - 0.5f), kPx * kRows, kGut);
    } else {
        const float blush = 4.0f + 8.0f * give + 4.0f * struck;
        round(cv, 249 + over, top + 51, blush, 0.7f * blush, blend(0xf06048, kNear[1], 0.3f + 0.7f * give));
        const int far = at + 45, lift = nearest(7.0f * m.stroke);
        arm(cv, shoulder, {shoulder.x + (at - shoulder.x) * 9 / 20, cy + 135}, {at + 3, on + 24}, kNear);
        draw(cv, cast, kClaw, far - 15 + shakes, cy + dipAt(far) - 12 - lift, lane, lit);
        draw(cv, cast, kClaw, at - 15 + shakes, on - 12 + lift, lane, lit);
    }
    // the dust, or the breath: each mote grows with a click, drifts up and is gone
    const int from = bowed ? at : end - 12;
    for (int k = 0; k < kMotes; ++k) {
        const int s = (v[bw::AIR] / 8 + k) / kMotes;
        if (s == 0) continue;
        const float way = (float)(ms % 5200u) / 5200.0f + (float)(k * 5 % kMotes) / (float)kMotes, up = way - floorf(way);
        const int px = from + nearest((float)(k * 37 % 90 - 45) + (bowed ? 30.0f : 210.0f) * up), py = cy + dipAt(from) - 18 + k * 29 % 36 - nearest((bowed ? 132.0f : 60.0f) * up);
        cv.fill(px, py, s + 3, s + 3, kGut, nearest(200.0f * sinf(kPi * up)), (s + 3) / 2);
    }
}

}  // namespace scenes
}  // namespace gfx

#endif
