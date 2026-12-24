// BOW's scene: the window next door. It stands open on a lamplit room, and in it is somebody who practises: a cello, a reed pipe, a flute. Tiny sits on
// the sill outside and listens.
//   HAND      what she plays
//   PRESS     how she leans on it: upright and light, or folded over it; the bow's stick bends to its hair, the breath swells
//   PLACE     where the bow crosses the string, from the bridge to the neck; how high the pipe is held
//   BRIGHT    the lamp, from an ember to all it has, in the room and on the wall round the window
//   AIR       how many motes rise in its light
//   VIBRATO   how far the hand rocks on the neck, blurred; the string swings the wider, a pipe's breath waves
//   SPEED     how quickly, and how high the elbow goes for it
//   GLIDE     how far and how long the hand slides into a note, and the trail it leaves
//   VEL PRESS how far she throws herself into each hit; the bow's hair lies flatter
//   TUNE      where the finger stops the string or the pipe
//   BODY      the wood, from thin and grey to deep and red, and how far it glows while it sounds
//   SIZE      from a child's cello to a double bass, from a whistle to a long pipe
//   ATTACK, DECAY, SUSTAIN, RELEASE  the curtain, which hangs at both sides of the window: its hem is lifted as high as the note is loud,
//             as slowly as it comes, is held there, and falls again. A note is a breath of wind that runs along it
// Each note turns the bow round (Moves::stroke). In a rest the string is still, a pipe comes down, she looks up, and Tiny looks round at you.
// The place and its figures: tools/art/next_door.py.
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

// Where tools/art/next_door.py paints the window, in page pixels, and its figures.
constexpr int kLeft = 240, kTop = 63, kWide = 480, kTall = 363, kSill = 444, kCatX = 651;
constexpr Figure kCello = {1, 1, 90, 136}, kChair = {94, 1, 74, 60}, kBacks[] = {{94, 64, 32, 36}, {128, 64, 32, 36}, {162, 64, 32, 36}}, kEars = {94, 102, 32, 36}, kSees = {128, 102, 32, 36}, kHeads[] = {{200, 1, 26, 26}, {227, 1, 26, 26}};
constexpr int kSpikeX = 73, kSpikeY = 128;   // where the cello stands, in its figure
constexpr float kLargest = 1.24f, kTiltSin = 0.2924f, kTiltCos = 0.9563f;
constexpr uint32_t kBreath = 0xfce098, kSkin = 0xe0a47c, kWool[] = {0, 0x1c4854, 0x24606c, 0x2c7c7c}, kDark = 0x281820;   // her jumper, from the side away from the lamp to the side that has its light
constexpr int kMotes = 40;
const uint8_t kFlat[kWaveCols] = {};   // Canvas::columns, all in one colour

struct Dot { float x, y; };
__attribute__((noinline)) Dot along(Dot a, Dot b, float u) { return {between(a.x, b.x, u), between(a.y, b.y, u)}; }
__attribute__((noinline)) Dot off(Dot a, Dot way, float d) { return {a.x + way.x * d, a.y + way.y * d}; }   // `d` from a, that way
__attribute__((noinline)) uint32_t blend(uint32_t a, uint32_t b, float part) { return mix(a, b, nearest(255.0f * part)); }   // `part`, 0..1, of the way from b to a

// A limb, a rod, a string: from a to b, `ra` thick (from its middle out) at a and `rb` at b, in columns an art pixel wide.
__attribute__((noinline)) void limb(Canvas& cv, Dot a, Dot b, float ra, float rb, uint32_t c, int alpha = 255) {
    if (b.x < a.x) { const Dot d = a; a = b; b = d; const float r = ra; ra = rb; rb = r; }
    const int from = (int)floorf(fminf(a.x - ra, b.x - rb) / kPx), to = (int)ceilf(fmaxf(a.x + ra, b.x + rb) / kPx), n = to - from < kWaveCols ? to - from : kWaveCols;
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int i = 0; i < n; ++i) lo[i] = 32000, hi[i] = -32000;
    const float dx = b.x - a.x, dy = b.y - a.y, thin = fminf(ra, rb) > 3.0f ? fminf(ra, rb) : 3.0f;
    const int steps = 1 + (int)(sqrtf(dx * dx + dy * dy) / thin * 1.4f);
    for (int k = 0; k <= steps; ++k) {
        const float u = (float)k / (float)steps, r = between(ra, rb, u), x = a.x + dx * u, y = a.y + dy * u;
        for (int i = (int)floorf((x - r) / kPx) - from; i < n; ++i) {
            const float off = (float)((from + i) * kPx) + 1.5f - x;
            if (off > r + 1.5f) break;
            if (i < 0) continue;
            const float in = r * r - off * off, half = in > 2.25f ? sqrtf(in) : 1.51f;
            const int top = nearest((y - half) / kPx) * kPx, foot = nearest((y + half) / kPx) * kPx;
            if (top < lo[i]) lo[i] = (int16_t)top;
            if (foot > hi[i]) hi[i] = (int16_t)foot;
        }
    }
    for (int i = 0; i < n; ++i) if (hi[i] < lo[i]) lo[i] = hi[i] = 0;
    cv.columns(from * kPx, lo, hi, kFlat, n, c, c, kPx, alpha);
}
__attribute__((noinline)) void line(Canvas& cv, Dot a, Dot b, uint32_t c, int alpha = 255) { limb(cv, a, b, 0.2f, 0.2f, c, alpha); }
// A sleeve, or a back: three places and how thick it is at each. Its edge has the lamp's light, `lit`, a sleeve's only past the elbow: over the coat
// there is none. A back is in shade behind, a sleeve underneath.
__attribute__((noinline)) void wool(Canvas& cv, Dot a, Dot b, Dot c, float ra, float rb, float rc, uint32_t lit, bool sleeve) {
    for (int k = 0; k < 4; ++k) {   // count-ok: the edge, then its tones
        const float in = k == 0 ? 0.0f : k == 1 ? 0.0f : k == 2 ? 0.24f : 0.32f, less = k < 2 ? 0.0f : 2.5f;
        auto one = [&](Dot p, Dot q, float rp, float rq) {
            const Dot by = k == 1 ? Dot{sleeve ? -0.8f : -2.6f, sleeve ? 2.8f : 2.0f} : Dot{sleeve ? 0.5f : 0.94f, sleeve ? -0.86f : -0.34f};
            limb(cv, off(p, by, k == 1 ? 1.0f : in * rp - less), off(q, by, k == 1 ? 1.0f : in * rq - less), rp * (1.0f - in) - 0.4f * less, rq * (1.0f - in) - 0.4f * less, k ? kWool[k] : lit);
        };
        if (k || !sleeve) one(k ? a : along(a, b, 0.2f), b, ra, rb);
        one(k || !sleeve ? b : along(b, c, 0.35f), c, rb, rc);
    }
}
// An arm, from the shoulder to the hand. Its elbow hangs `low` below the two, less as the arm is stretched, and `back` of that behind them.
__attribute__((noinline)) void arm(Canvas& cv, Dot from, Dot to, float thick, float low, uint32_t lit, float back = 0.0f) {
    const float dx = to.x - from.x, dy = to.y - from.y, bend = fmaxf(low - 0.36f * sqrtf(dx * dx + dy * dy), 6.0f);
    const Dot elbow{(from.x + to.x) * 0.5f - back * bend, (from.y + to.y) * 0.5f + bend};
    wool(cv, from, elbow, along(elbow, to, 0.88f), thick, 0.86f * thick, 0.7f * thick, lit, true);
}
void fist(Canvas& cv, Dot at, uint32_t lit) {
    round(cv, nearest(at.x), nearest(at.y), 10.0f, 10.0f, lit);
    round(cv, nearest(at.x) - 3, nearest(at.y) + 1, 9.0f, 9.0f, kSkin);
}
void draw(Canvas& cv, const Backdrop& cast, const Figure& f, int x, int y, uint32_t c, uint32_t lit, int size = 256, int alpha = 255) {
    cv.figure(x / kPx * kPx, y / kPx * kPx, f.w, f.h, cast, f.x, f.y, c, lit, 0, alpha, 0, 0, size);
}

// The curtain: ATTACK, DECAY, SUSTAIN and RELEASE. It hangs at both sides of the window and is lifted between them, as loud as the note is there. Its
// corners are between the pixels: a click of a time is less than one.
void curtain(Canvas& cv, const Envelope& env, const Moves& m, float loud) {
    constexpr float kLow = kTop + 93, kHigh = kTop + 21, kScale = 13.0f;
    const float ms[] = {(float)env.attack, (float)env.decay, (float)env.release}, held = kLow - 0.001f * (float)env.sustain * (kLow - kHigh - 18.0f);
    Dot at[] = {{kLeft + 3, kLow}, {0, kHigh}, {0, held}, {0, held}, {kLeft + kWide - 3, kLow}};
    at[1].x = at[0].x + 12.0f + kScale * root4(ms[0]);
    at[2].x = at[1].x + 12.0f + kScale * root4(ms[1]);
    at[3].x = at[4].x - 12.0f - kScale * root4(ms[2]);
    const float age = (float)m.past[0], wind = age < ms[0] ? between(at[0].x, at[1].x, age / ms[0]) : age < ms[0] + ms[1] ? between(at[1].x, at[2].x, (age - ms[0]) / ms[1]) : at[3].x;
    int16_t *const top = gColumns.a, *const hem = gColumns.b;
    uint8_t* const fold = gColumns.pick;
    constexpr int kCols = kWide / kPx;
    for (int pass = 0; pass < 3; ++pass) {   // count-ok: the cloth and its deep folds, the folds that have the light, and the braid along its hem
        int s = 0;
        for (int i = 0; i < kCols; ++i) {
            const float x = (float)(kLeft + i * kPx);
            while (s < 3 && x > at[s + 1].x) ++s;
            float u = (x - at[s].x) / (at[s + 1].x - at[s].x);
            u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
            const float far = (x - wind) / 42.0f, y = between(at[s].y, at[s + 1].y, u * u * (3.0f - 2.0f * u)), puff = 9.0f * loud / (1.0f + far * far), wave = sinf(0.19f * x + 1.6f * sinf(0.037f * x) + 0.25f * puff);
            hem[i] = (int16_t)nearest(y + 2.0f * wave - puff);
            top[i] = (int16_t)(pass == 2 ? hem[i] - 5 : kTop);
            fold[i] = pass == 0 && wave < -0.35f;
            if (pass == 1 && wave < 0.6f) hem[i] = top[i];
        }
        cv.columns(kLeft, top, hem, fold, kCols, pass == 2 ? 0xe0a080 : pass ? 0xb45c5c : 0x8c3c50, 0x5c2844, kPx);
    }
}

}  // namespace

void nextDoor(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const int16_t* v = in.v;
    const Moves& m = in.moves;
    const uint32_t ms = m.runMs;
    const Turn turn{in.turnMs, in.turnWay};
    auto part = [&](int p) { return (float)v[p] * 0.001f; };
    const float press = part(bw::PRESS), place = part(bw::PLACE), bright = part(bw::BRIGHT), body = part(bw::BODY), size = part(bw::SIZE), tune = (float)(v[bw::TUNE] + 360) / 600.0f;
    const Envelope env{v[bw::ATTACK], v[bw::DECAY], v[bw::SUSTAIN], v[bw::RELEASE]};
    const float loud = m.heard * env.at((float)m.past[0]);
    // what she plays goes down behind the sill, and the next comes up
    const float gone = in.swap.part(bw::HAND), away = gone < 0.5f ? 2.0f * gone : 2.0f - 2.0f * gone;
    const int hand = gone < 0.5f ? in.swap.was : v[bw::HAND];
    const float spring = turn.spring() * (gone < 1.0f || in.swap.ms < 600 ? 0.3f : 1.0f);
    const float dropped = away * away * away * (4.0f - 3.0f * away), ready = m.heard * m.heard * (3.0f - 2.0f * m.heard);   // dropped: both hands are in the lap; ready: a pipe is at the mouth

    // the lamp on the wall outside, and on the sill
    cv.stroke(kLeft - 18, kTop - 15, kWide + 36, kTall + 30, 15, 0xffb060, false, nearest(200.0f * bright));
    const int lies = nearest((36.0f + 384.0f * bright) / kPx) * kPx;   // how far along the sill, both ways from the lamp
    cv.fill(kLeft - 36, 432, kWide + 72, 3, blend(0xd08870, 0x74405c, bright));
    cv.fill(624 - lies, 429, lies + (lies < 132 ? lies : 132), 3, blend(0xfff0c8, 0xb06050, bright));

    cv.pushClip(kLeft, kTop, kWide, kTall);
    // (the room is painted as it is at 60: over that it is flooded with light, and under it all that is in it goes dark)
    const float dim = 1.0f - bright / 0.6f, flare = 2.5f * bright - 1.5f;
    if (flare > 0.0f) cv.fill(kLeft, kTop, kWide, kTall, 0xffb84c, nearest(115.0f * flare));
    const int glow = nearest(110.0f * loud * body);
    const uint32_t wood = mix(0xf08038, blend(0x8c2418, 0xc49c68, body), glow), shine = blend(0xf89058, 0xf8dca8, body), amber = 0xffd890;
    const float sink = 300.0f * dropped, breath = 2.0f * swaying(ms, 3600);
    // she leans from the hip
    const float give = part(bw::VEL_PRESS), thrust = give * m.heard * ringing(m, 60.0f, 220.0f), lean = 0.02f + 0.10f * thrust + 0.30f * press + 0.06f * give + 0.05f * spring + 0.03f * loud * swaying(ms, 2300), cs = cosf(lean), sn = sinf(lean);
    constexpr Dot kHip{336, 351};
    auto leant = [&](float x, float y) { x -= kHip.x; y -= kHip.y; return Dot{kHip.x + x * cs - y * sn, kHip.y + x * sn + y * cs}; };
    const Dot chest = leant(336, 264), neck = leant(345, 234 + breath), shoulder = leant(345, 258 + breath);
    const Dot face{neck.x - 33.0f, neck.y - 69.0f + 6.0f * press};

    // the finger: where TUNE stops the string, sliding in by GLIDE, rocking by VIBRATO and SPEED
    const Dot rest{414, 336};
    const float slid = (m.quick.n & 1 ? 42.0f : -42.0f) * expf(-3.0f * (float)m.past[0] / (1.0f + (float)v[bw::GLIDE])), seen = 0.6f * (1.0f - m.heard);   // (what a knob does to a note shows in a rest too)
    const float rock = 26.0f * part(bw::VIBRATO), shake = loud * swung(m, Lfo::Sine, 0.01f * (float)v[bw::SPEED]), at = slid + rock * (shake - seen), quick = 12.0f * logf(0.02f * (float)v[bw::SPEED]);
    const uint32_t gut = blend(blend(lane, 0xfff0d8, 0.5f), 0xe0c0a0, 0.55f + 0.45f * loud);
    // the cello stands between her knees; a pipe goes over all but her hands
    round(cv, 510, 414, 48.0f + 96.0f * body, 6.0f + 15.0f * body, 0xff8038, nearest((50.0f + 60.0f * loud) * (0.5f + 0.5f * body)));   // the floor shines under the wood
    auto her = [&] {
        draw(cv, cast, kChair, 267, 258, wood, amber);
        wool(cv, kHip, chest, neck, 33.0f, 30.0f, 16.0f, amber, false);
    };
    Dot from;       // where the motes rise
    Dot stop, way, other;  // the finger, the other hand, and which way the neck or the pipe runs from it
    if (hand == bw::kBow) {
        const float k = 0.72f + 0.52f * size, px = 3.0f * k;
        const Dot spike{516.0f + 9.0f * press, 420.0f + sink};
        auto on = [&](float x, float y) { return Dot{spike.x + (x * kTiltCos - y * kTiltSin) * px, spike.y - (x * kTiltSin + y * kTiltCos) * px}; };   // up the cello from its spike, y; across it, x
        const int part256 = nearest(256.0f * k / kLargest);
        draw(cv, cast, kCello, nearest(spike.x) - kSpikeX * kPx * part256 / 256, nearest(spike.y) - kSpikeY * kPx * part256 / 256, wood, shine, part256);
        her();
        way = {-kTiltSin, -kTiltCos};
        stop = off(on(1.0f, 82.0f - 26.0f * tune), way, at);
        // the string: two straight lines from the finger to the bridge, and the corner between them that runs round while the note sounds
        const Dot bridge = on(0.0f, 20.0f), cross = on(-0.6f - 1.6f * press, 22.0f + 20.0f * place);
        const uint32_t lap = (uint32_t)(760.0f - 380.0f * tune);
        const float phase = 2.0f * (float)(ms % lap) / (float)lap, corner = phase < 1.0f ? phase : 2.0f - phase, bulge = (phase < 1.0f ? 1.0f : -1.0f) * (40.0f + rock * (1.0f + shake)) * corner * (1.0f - corner) * loud;
        Dot kink = along(stop, bridge, corner), was = kink;
        kink.x += bulge; was.x -= bulge;
        line(cv, on(0.0f, 91.0f), stop, gut, 130);
        for (int now = loud > 0.05f ? 0 : 1; now < 2; ++now) {   // count-ok: where it was, faint, and where it is
            const Dot& d = now ? kink : was;
            line(cv, stop, d, now ? gut : lane, now ? 255 : 110);
            line(cv, d, bridge, now ? gut : lane, now ? 255 : 110);
        }
        // the bow
        const float hold = 50.0f + 36.0f * m.stroke;   // (the hand stays in front of the coat)
        const Dot kBow{1.0f, -0.12f}, frog = off(cross, kBow, -hold), tip = off(frog, kBow, 198.0f);
        const Dot middle{frog.x + 99.0f, frog.y - 27.0f + 12.0f * press};
        const float hair = 0.9f + 1.6f * give + 0.5f * thrust;
        limb(cv, frog, cross, hair, hair, 0xfff0d0);
        limb(cv, cross, tip, hair, 0.9f, 0xfff0d0);
        const Dot heel{frog.x, frog.y - 12.0f};
        limb(cv, heel, middle, 3.0f, 2.4f, kDark);
        limb(cv, middle, {tip.x, tip.y - 6.0f}, 2.4f, 2.4f, kDark);
        limb(cv, heel, frog, 5.0f, 5.0f, kDark);
        limb(cv, {tip.x, tip.y - 7.0f}, tip, 2.4f, 1.5f, kDark);
        other = along(heel, rest, dropped);
        from = cross;
        arm(cv, shoulder, other, 17.0f, 78.0f, amber, 0.8f);
    } else {
        const bool flute = hand == bw::kFlute;
        const float angle = (flute ? 0.24f - 0.45f * place : 1.0f - 0.6f * place) + 0.1f * press + 0.05f * spring + 0.35f * (1.0f - ready), n = (flute ? 174.0f : 159.0f) * (0.75f + 0.4f * size), wide = 0.75f + 0.4f * size;
        way = {cosf(angle), sinf(angle)};
        const Dot mouth{face.x + 57.0f, face.y + 48.0f}, low{mouth.x + 12.0f, mouth.y + 42.0f};
        Dot a = along(low, mouth, ready);
        a.y += sink;
        const Dot end = off(a, way, n);
        const float lift = 9.0f * m.stroke;
        const Dot across{-way.y, way.x};
        stop = off(a, way, (0.72f - 0.2f * tune) * n + at);
        const Dot near = off(a, way, (0.42f - 0.12f * tune) * n + at);
        other = along(off(near, across, 4.0f - lift), rest, dropped);
        her();
        arm(cv, shoulder, along(stop, rest, dropped), 15.0f, 120.0f - quick, amber);
        arm(cv, shoulder, other, 16.0f, 104.0f, amber);
        const uint32_t dark = mix(0x30141c, wood, 120);
        limb(cv, a, end, flute ? 5.0f * wide : 4.0f, (flute ? 5.4f : 7.0f) * wide, dark);
        if (!flute) limb(cv, off(a, way, 0.86f * n), end, 6.0f * wide, 18.0f * wide, dark);
        limb(cv, a, off(a, way, 12.0f), 3.0f, 4.0f, 0xf0d8b0);   // where her lips are
        line(cv, off(off(a, way, 15.0f), across, -3.0f), off(off(end, way, -6.0f), across, -4.0f * wide), shine);
        // the breath, in the lamp's own light: a band that comes apart as it goes, and is gone over the table. A flute's is one round wave, a reed's has its buzz on it
        const int x0 = nearest(end.x) / kPx * kPx + 9, cols = (684 - x0) / kPx;
        if (loud > 0.03f && dropped < 0.1f && cols > 2) {
            const float wave = 2.0f * kPi / (174.0f - 96.0f * tune), run = 2.0f * kPi * (float)(ms % 1100u) / 1100.0f, tall = (9.0f + 21.0f * press) * loud * (1.0f + 0.027f * rock * shake), thick = 2.0f + (flute ? 5.5f : 4.5f) * loud;
            for (int i = 0; i < cols; ++i) {
                const float x = (float)(i * kPx), a1 = wave * x - run, s = flute ? sinf(a1) : 0.8f * sinf(a1) + (0.2f + 0.3f * press) * sinf(3.0f * a1), y = end.y + 30.0f * way.y * (1.0f - expf(-x / 60.0f)) + (tall * s + 0.5f * rock * sinf(0.09f * x - 4.0f * shake) * loud) * (x < 60.0f ? x / 60.0f : 1.0f);
                const int far = 3 * i / cols, c = x0 / kPx + i;   // whole, then half of its pixels, then a quarter
                for (int row = nearest((y - thick) / kPx); row <= nearest((y + thick) / kPx); ++row)
                    if (far == 0 || (far == 1 ? !((c + row) & 1) : !(c & 1) && !((row + c / 2) & 1))) cv.fill(c * kPx, row * kPx, kPx, kPx, kBreath, nearest(230.0f * (0.4f + 0.6f * loud)));
            }
        }
        from = end;
    }
    const Dot finger = along(stop, rest, dropped);
    if (hand == bw::kBow) arm(cv, shoulder, finger, 16.0f, 96.0f - quick, amber);
    if (dropped < 0.1f) {
        // GLIDE's trail, and VIBRATO's blur: the hand's edge on each side of itself
        const float slides = fmaxf(seen, fabsf(slid) / 42.0f * loud), trail = (slid < 0.0f ? -1.0f : 1.0f) * (v[bw::GLIDE] > 0 ? 12.0f + 26.0f * turns((float)v[bw::GLIDE]) : 0.0f);
        limb(cv, stop, off(stop, way, hand == bw::kBow ? -trail : fabsf(trail)), 8.0f, 3.0f, kSkin, nearest(150.0f * slides));
        for (int side = -1; side < 2; side += 2) {   // count-ok: one on each side
            const Dot d = off(stop, way, (4.0f + 0.27f * rock) * (float)side);
            limb(cv, d, d, 9.0f, 9.0f, kSkin, nearest((40.0f + 110.0f * part(bw::VIBRATO)) * fmaxf(seen, loud) * fminf(rock, 1.0f)));
        }
    }
    fist(cv, other, amber);
    fist(cv, finger, amber);
    draw(cv, cast, kHeads[m.heard > 0.0f ? 0 : 1], nearest(face.x), nearest(face.y), lane, amber);
    // the motes: each drifts up through the light and is gone
    for (int k = 0; k < kMotes; ++k) {
        const float there = 0.0395f * (float)v[bw::AIR] + 0.3f - (float)k;
        if (there <= 0.0f) break;
        const float rise = (float)((ms + 2080u + 2990u * (uint32_t)k) % 5200u) / 5200.0f;
        const int wide = k % 5 ? 3 : 6;
        cv.fill(nearest(from.x + 30.0f * rise) + k * 37 % 120 - 60, nearest(from.y - 180.0f * rise) + k * 29 % 60 - 24, wide, wide, k % 4 ? 0xfff4c8 : blend(lane, 0xffffff, 0.6f), nearest(230.0f * sinf(kPi * rise) * (there < 1.0f ? there : 1.0f)));
    }
    curtain(cv, env, m, loud);
    if (dim > 0.0f) {   // an ember stays in the lamp, and its edge on all that it lit
        cv.fill(kLeft, kTop, kWide, kTall, 0x2c0c1c, nearest(168.0f * dim));
        for (int k = 0; k < 6; ++k) cv.fill(606 - 3 * k, 252 + 9 * k, 39 + 6 * k, 9, k < 3 ? 0xc06028 : 0xf0a048, nearest((60.0f + 24.0f * (float)k) * dim));   // count-ok: its shade, from the top
    }
    cv.popClip();

    // Tiny: the tail curls through a long note, an ear turns as one breaks a quiet, and when all has been still a while Tiny looks round
    const uint32_t edge = blend(0xffe0a0, 0x94503c, 0.15f + 0.85f * bright);
    const float curl = 2.0f * m.heard * (float)(m.past[0] < 1500 ? m.past[0] : 1500) / 1500.0f;
    draw(cv, cast, m.heard <= 0.0f ? kSees : m.heard < 1.0f ? kEars : kBacks[nearest(curl)], kCatX, kSill - 36 * kPx, lane, edge, 256, nearest(255.0f - 110.0f * fmaxf(dim, 0.0f)));
}

}  // namespace scenes
}  // namespace gfx

#endif
