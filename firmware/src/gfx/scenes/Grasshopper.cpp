// BOW's scene: a grasshopper on a mushroom, down in the grass at the end of the day. What it holds is what drives the string: a fiddle and its bow, a
// reed pipe, a flute. The sound is a line as wide as the page: the string that swings, or the breath that leaves the pipe.
//   HAND      what it plays
//   PRESS     how hard it leans on it: it sinks, the string gives under the bow, the wave grows from round to sharp, and at last it bares its teeth
//   PLACE     where along the string the bow crosses, or where the pipe is held
//   BRIGHT    the low sun behind it, from an ember to all the sky it has
//   AIR       the dust off the hair, the breath beside the pipe
//   VIBRATO   how far its feelers wave, SPEED how closely
//   GLIDE     the mark the finger leaves on the neck, or a ring of breath round the pipe
//   VEL PRESS the same stroke played softly: a fainter bow, lifted off as far
//   TUNE      where the finger stops the string, how long the pipe's waves are
//   SIZE      from a violin to a double bass; BODY from pale wood to deep red, and the gleam on it
//   ATTACK, DECAY, SUSTAIN, RELEASE  the hill on the right, a midge round each of the times, and the snail that rests on it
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
constexpr int kLine = 201, kNeckX = 318, kSunX = 640, kSunY = 270, kMeadow = 381, kFoot = 432, kHillX = 486, kHillTop = 339;
constexpr uint32_t kLeaf = 0x78a444, kLeafLit = 0xc8d470, kLeafDark = 0x1c3c28, kGut = 0xf8f0dc, kInk = 0x181420, kHill = 0x24483c, kHillLit = 0x4c7a48;
constexpr Figure kBody = {0, 1, 88, 72}, kHeads[] = {{180, 1, 40, 36}, {222, 1, 40, 36}, {264, 1, 40, 36}}, kFiddle = {90, 1, 88, 48}, kScroll = {90, 52, 20, 18};
constexpr Figure kBow = {112, 52, 26, 76}, kPipes[] = {{142, 52, 124, 28}, {142, 84, 124, 12}}, kSnail = {142, 100, 26, 16}, kClaw = {172, 100, 12, 12};
constexpr int kMotes = 12;

void draw(Canvas& cv, const Backdrop& cast, const Figure& f, int x, int y, uint32_t c, uint32_t lit, int size = 256, int alpha = 255) {
    cv.figure(x, y, f.w, f.h, cast, f.x, f.y, c, lit, 0, alpha, 0, 0, size);
}
// A thin leg from the shoulder to what it holds, hanging `sag` px in its middle.
void leg(Canvas& cv, int x0, int y0, int x1, int y1, int sag) {
    int16_t* const ys = gColumns.a;
    const int n = x1 - x0;
    if (n < 2 * kPx) return;
    for (int i = 0; i < n; ++i) {
        const float u = (float)(i / kPx * kPx) / (float)n;
        ys[i] = (int16_t)nearest((float)y0 + (float)(y1 - y0) * u + 4.0f * (float)sag * u * (1.0f - u));
    }
    cv.curve(x0, ys, n, 12, kLeafDark);
    for (int i = 0; i < n; ++i) ys[i] -= 1;
    cv.curve(x0, ys, n, 6, kLeaf);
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
    const int hand = v[bw::HAND];
    const bool bowed = hand == bw::kBow;
    const float press = part(bw::PRESS), place = part(bw::PLACE), bright = part(bw::BRIGHT), loud = m.heard;
    const int size = 128 + v[bw::SIZE] * 128 / 1000;
    auto sized = [size](int artPx) { return artPx * kPx * size / 256; };
    const uint32_t lit = mix(lane, 0xffffff, 140), wood = mix(0x84261a, 0xe4c48c, nearest(255.0f * part(bw::BODY))), sheen = mix(wood, 0xffe0a8, 130);

    // the sun, down to the meadow's edge, and the ring round it that a note lights
    const uint32_t sun = mix(0xffd488, 0x9c4038, nearest(255.0f * bright));
    const float r = 30.0f + 141.0f * bright;
    cv.pushClip(0, 0, kWidth, kMeadow);
    round(cv, kSunX, kSunY, r + 15.0f + 24.0f * loud, r + 15.0f + 24.0f * loud, mix(sun, 0x2c5450, 110));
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

    // it sinks as it leans on what it plays; a new thing in its hands comes up from below
    const int cy = kLine + nearest(21.0f * press + 9.0f * turn.spring() + 45.0f * (1.0f - in.swap.part(bw::HAND)));
    const int top = cy - 90;
    // its feelers, behind its head
    for (int k = 0; k < 2; ++k) {   // count-ok: two
        constexpr int kLong = 150;
        int16_t* const ys = gColumns.a;
        const float close = 1.0f + (float)v[bw::SPEED] * 0.011f, sway = 0.6f * swaying(ms, 2600, (float)k);
        for (int i = 0; i < kLong; ++i) {
            const float u = (float)(k ? i / kPx * kPx : kLong - i / kPx * kPx) / (float)kLong;
            ys[i] = (int16_t)(top + 3 - nearest(42.0f * sinf(1.9f * u) + u * (9.0f * sway + 27.0f * part(bw::VIBRATO) * sinf(close * 4.0f * u + 2.0f * sway))));
        }
        cv.curve(k ? 282 : 255 - kLong, ys, kLong, 6, k ? kLeaf : 0x3c7038);
    }
    draw(cv, cast, kBody, 42, 174, lane, lit);

    // what it plays, and the line that sounds: from x0, where it is held, to x1
    int x0, x1, at, end;
    if (bowed) {
        const int body = kNeckX + sized(88);
        end = body + sized(56);
        x0 = kNeckX + sized(41);
        x1 = end - nearest((float)((end - x0) * (v[bw::TUNE] + 360)) * 0.001f);
        at = x0 + 12 + nearest(place * 0.62f * (float)(end - x0));
        leg(cv, 246, 252, x1 + 6, cy + 18, 84);
        cv.fill(body - 6, cy - sized(3), end - body + 9, 2 * sized(3), kInk);
        draw(cv, cast, kFiddle, kNeckX, cy - sized(24), wood, sheen, size);
        draw(cv, cast, kScroll, end, cy - sized(9), wood, sheen, size);
    } else {
        const Figure& f = kPipes[hand - 1];
        end = kNeckX + sized(f.w);
        x0 = end;
        x1 = kWidth;
        at = kNeckX + 48 + nearest(place * (float)(end - kNeckX - 96));
        leg(cv, 246, 252, at + 6, cy + 24, 60);
        draw(cv, cast, f, kNeckX, cy - sized(f.h) / 2, wood, sheen, size);
    }
    cv.fill(kNeckX + 24, cy - (bowed ? sized(15) : 6), v[bw::BODY] * 126 / 1000, kPx, 0xffe0a8, 170);   // the varnish: the deeper, the more it gleams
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
            ys[i] = (int16_t)(cy + nearest(y));
        }
        cv.curve(x0, ys, n, 2 * kPx, bowed ? mix(0xffffff, 0xd8c8a8, nearest(255.0f * loud)) : mix(lit, 0x3c6450, 165 + nearest(90.0f * loud)));
    }
    // the mark of a slide, up to the finger
    const int slid = nearest(42.0f * turns((float)v[bw::GLIDE])), finger = bowed ? x1 : at;
    if (slid > 0) cv.fill(finger - 15 - slid, cy + 3, slid, 2 * kPx, lit, 200);
    draw(cv, cast, kClaw, finger - 15 + nearest(9.0f * part(bw::VIBRATO) * swung(m, Lfo::Sine, 0.01f * (float)v[bw::SPEED])), cy - 9, lane, lit);
    draw(cv, cast, kHeads[bowed ? (press > 0.7f ? 2 : 0) : 1], 213, top - 9, lane, lit);
    // the bow, over the strings: the soft one behind it, lifted off
    const float stroke = 21.0f * swaying(ms, 1500);
    const int row = 38 + nearest(stroke), bx = at - kPx * 23 + kPx * 15 * row / 73, by = cy + nearest(3.0f + 21.0f * press) - kPx * row;
    const int softX = (v[bw::VEL_PRESS] * 84 + 500) / 1000, softY = v[bw::VEL_PRESS] * 84 / 1000;
    if (bowed) {
        draw(cv, cast, kBow, bx - 6 - softX, by - softY, lane, lit, 256, 75);
        leg(cv, 252, 240, bx + 21, by + 210, 45);
        draw(cv, cast, kBow, bx, by, lane, lit);
    } else {
        draw(cv, cast, kClaw, at - 21 - softX, cy - 9 - softY, lane, lit, 256, 100);
    }
    // the dust, or the breath: each mote grows with a click, drifts up and is gone
    const int from = bowed ? at : end - 12;
    for (int k = 0; k < kMotes; ++k) {
        const int s = (v[bw::AIR] / 8 + k) / kMotes;
        if (s == 0) continue;
        const float way = (float)(ms % 5200u) / 5200.0f + (float)(k * 5 % kMotes) / (float)kMotes, up = way - floorf(way);
        const int px = from + nearest((float)(k * 37 % 90 - 45) + (bowed ? 30.0f : 210.0f) * up), py = cy - 18 + k * 29 % 36 - nearest((bowed ? 132.0f : 60.0f) * up);
        cv.fill(px, py, s + 3, s + 3, kGut, nearest(200.0f * sinf(kPi * up)), (s + 3) / 2);
    }
}

}  // namespace scenes
}  // namespace gfx

#endif
