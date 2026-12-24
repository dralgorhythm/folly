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
//   ATTACK, DECAY, SUSTAIN, RELEASE  the curtain, gathered up over the window: its hem falls as far as the note is loud and as slowly as the note comes,
//             hangs there, and goes up again. A note is a breath of wind that runs along it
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
constexpr Figure kCello = {1, 1, 90, 136}, kChair = {94, 1, 74, 60}, kBacks[] = {{94, 64, 32, 36}, {128, 64, 32, 36}, {162, 64, 32, 36}}, kEars = {94, 102, 32, 36}, kSees = {128, 102, 32, 36}, kHeads[] = {{200, 1, 20, 20}, {224, 1, 20, 20}};
constexpr int kSpikeX = 73, kSpikeY = 128;   // where the cello stands, in its figure
constexpr float kLargest = 1.24f, kTiltSin = 0.2924f, kTiltCos = 0.9563f;
constexpr uint32_t kPale = 0xfffae4, kSkin = 0xe0a47c, kWool[] = {0x1c4854, 0x5ca49c, 0x2c707c}, kDark = 0x281820;   // her jumper: away from the lamp, looking at it, and the rest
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
// What wool covers: an edge in shade, one in the light, and the rest over both.
__attribute__((noinline)) void wool(Canvas& cv, Dot a, Dot b, float ra, float rb) {
    for (int k = 0; k < 3; ++k) { const Dot by{k == 0 ? -2.0f : 2.0f, k == 0 ? 2.0f : -2.0f}; limb(cv, k < 2 ? off(a, by, 1.0f) : a, k < 2 ? off(b, by, 1.0f) : b, ra - 1.0f, rb - 1.0f, kWool[k]); }   // count-ok: its tones
}
// An arm, from the shoulder to the hand. Its elbow hangs below the two and never behind the back.
__attribute__((noinline)) void arm(Canvas& cv, Dot from, Dot to, float thick, float high = 0.0f) {
    const float dx = to.x - from.x, dy = to.y - from.y, bend = 72.0f - 0.36f * sqrtf(dx * dx + dy * dy);
    const Dot elbow{(from.x + to.x) * 0.5f + 6.0f, (from.y + to.y) * 0.5f + (bend > 3.0f ? bend : 3.0f) - high};
    wool(cv, from, elbow, thick, 0.85f * thick);
    wool(cv, elbow, along(elbow, to, 0.85f), 0.85f * thick, 0.7f * thick);
    limb(cv, to, to, 8.5f, 8.5f, kSkin);
}
void draw(Canvas& cv, const Backdrop& cast, const Figure& f, int x, int y, uint32_t c, uint32_t lit, int size = 256) {
    cv.figure(x / kPx * kPx, y / kPx * kPx, f.w, f.h, cast, f.x, f.y, c, lit, 0, 255, 0, 0, size);
}

// The curtain: ATTACK, DECAY, SUSTAIN and RELEASE. Its corners are EnvelopeLine's, between the pixels: a click of a time is less than one.
void curtain(Canvas& cv, const Envelope& env, const Moves& m, float loud) {
    constexpr float kUp = kTop + 15, kDown = kTop + 81, kHold = 58.0f, kScale = 9.6f;
    const float ms[] = {(float)env.attack, (float)env.decay, (float)env.release}, rest = 0.001f * (float)env.sustain, held = kUp + rest * (kDown - kUp - 6.0f);
    Dot at[] = {{kLeft + 3, kUp}, {0, kDown}, {0, held}, {0, held}, {0, kUp}};
    at[1].x = at[0].x + 9.0f + kScale * root4(ms[0]);
    at[2].x = at[1].x + 12.0f + kScale * root4(ms[1]);
    at[3].x = at[2].x + kHold * (1.0f + rest);
    at[4].x = at[3].x + 12.0f + kScale * root4(ms[2]);
    const float age = (float)m.past[0], wind = age < ms[0] ? between(at[0].x, at[1].x, age / ms[0]) : age < ms[0] + ms[1] ? between(at[1].x, at[2].x, (age - ms[0]) / ms[1]) : at[3].x;
    int16_t *const top = gColumns.a, *const hem = gColumns.b;
    uint8_t* const fold = gColumns.pick;
    constexpr int kCols = kWide / kPx;
    for (int pass = 0; pass < 2; ++pass) {   // count-ok: the cloth, and the braid along its hem
        int s = 0;
        for (int i = 0; i < kCols; ++i) {
            const float x = (float)(kLeft + i * kPx);
            while (s < 3 && x > at[s + 1].x) ++s;
            float u = (x - at[s].x) / (at[s + 1].x - at[s].x);
            u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
            const float far = (x - wind) / 42.0f, y = between(at[s].y, at[s + 1].y, u * u * (3.0f - 2.0f * u)), puff = 9.0f * loud / (1.0f + far * far), wave = sinf(0.13f * x + 0.25f * puff);
            hem[i] = (int16_t)nearest(y + 2.0f * wave - puff);
            top[i] = (int16_t)(pass ? hem[i] - 6 : kTop);
            fold[i] = pass == 0 && wave > 0.35f;
        }
        cv.columns(kLeft, top, hem, fold, kCols, pass ? 0xe8b088 : 0x9c4450, 0xc06458, kPx);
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
    if (flare > 0.0f) cv.fill(kLeft, kTop, kWide, kTall, 0xffb84c, nearest(140.0f * flare));
    const int glow = nearest(110.0f * loud * body);
    const uint32_t wood = mix(0xf08038, blend(0x8c2418, 0x98846c, body), glow), shine = blend(0xf89058, 0xd8c8a8, body);
    const float sink = 300.0f * dropped, breath = 2.0f * swaying(ms, 3600);
    // she leans from the hip
    const float give = part(bw::VEL_PRESS), thrust = give * m.heard * ringing(m, 60.0f, 220.0f), lean = 0.02f + 0.10f * thrust + 0.30f * press + 0.04f * give + 0.05f * spring + 0.03f * loud * swaying(ms, 2300), cs = cosf(lean), sn = sinf(lean);
    constexpr Dot kHip{336, 351};
    auto leant = [&](float x, float y) { x -= kHip.x; y -= kHip.y; return Dot{kHip.x + x * cs - y * sn, kHip.y + x * sn + y * cs}; };
    const Dot chest = leant(334, 255), neck = leant(342, 219 + breath), shoulder = leant(340, 246 + breath);
    const Dot face{neck.x - 24.0f, neck.y - 54.0f + 6.0f * press};

    // the finger: where TUNE stops the string, sliding in by GLIDE, rocking by VIBRATO and SPEED
    const Dot rest{402, 330};
    const float slid = (m.quick.n & 1 ? 42.0f : -42.0f) * expf(-3.0f * (float)m.past[0] / (1.0f + (float)v[bw::GLIDE])), seen = 0.6f * (1.0f - m.heard);   // (what a knob does to a note shows in a rest too)
    const float rock = 14.0f * part(bw::VIBRATO), shake = loud * swung(m, Lfo::Sine, 0.01f * (float)v[bw::SPEED]), at = slid + rock * shake, quick = 12.0f * logf(0.02f * (float)v[bw::SPEED]);
    const uint32_t gut = blend(blend(lane, 0xfff0d8, 0.5f), 0xe0c0a0, 0.55f + 0.45f * loud);
    // the chair, her lap and her back; then what she plays, her arms over it, and her head over all
    round(cv, 528, 414, 48.0f + 96.0f * body, 6.0f + 15.0f * body, 0xff8038, nearest((50.0f + 60.0f * loud) * (0.5f + 0.5f * body)));   // the floor shines under the wood
    draw(cv, cast, kChair, 267, 258, wood, shine);
    wool(cv, kHip, chest, 33.0f, 29.0f);
    wool(cv, chest, neck, 29.0f, 15.0f);
    Dot from;       // where the motes rise
    Dot stop, way;  // the finger, and which way the neck or the pipe runs from it
    if (hand == bw::kBow) {
        const float k = 0.72f + 0.52f * size, px = 3.0f * k;
        const Dot spike{528.0f + 12.0f * press, 417.0f + sink};
        auto on = [&](float x, float y) { return Dot{spike.x + (x * kTiltCos - y * kTiltSin) * px, spike.y - (x * kTiltSin + y * kTiltCos) * px}; };   // up the cello from its spike, y; across it, x
        const int part256 = nearest(256.0f * k / kLargest);
        draw(cv, cast, kCello, nearest(spike.x) - kSpikeX * kPx * part256 / 256, nearest(spike.y) - kSpikeY * kPx * part256 / 256, wood, shine, part256);
        way = {-kTiltSin, -kTiltCos};
        stop = off(on(1.0f, 86.0f - 26.0f * tune), way, at);
        // the string: two straight lines from the finger to the bridge, and the corner between them that runs round while the note sounds
        const Dot bridge = on(0.0f, 20.0f), cross = on(-0.6f - 1.6f * press, 22.0f + 20.0f * place);
        const uint32_t lap = (uint32_t)(760.0f - 380.0f * tune);
        const float phase = 2.0f * (float)(ms % lap) / (float)lap, corner = phase < 1.0f ? phase : 2.0f - phase, bulge = (phase < 1.0f ? 1.0f : -1.0f) * (40.0f + 2.0f * rock * (1.0f + shake)) * corner * (1.0f - corner) * loud;
        Dot kink = along(stop, bridge, corner), other = kink;
        kink.x += bulge; other.x -= bulge;
        line(cv, on(0.0f, 91.0f), stop, gut, 130);
        for (int now = loud > 0.05f ? 0 : 1; now < 2; ++now) {   // count-ok: where it was, faint, and where it is
            const Dot& d = now ? kink : other;
            line(cv, stop, d, now ? gut : lane, now ? 255 : 110);
            line(cv, d, bridge, now ? gut : lane, now ? 255 : 110);
        }
        // the bow
        const float hold = 84.0f + 54.0f * m.stroke;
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
        arm(cv, shoulder, along(heel, rest, dropped), 16.0f);
        from = cross;
    } else {
        const bool flute = hand == bw::kFlute;
        const float angle = (flute ? 0.24f - 0.45f * place : 1.0f - 0.6f * place) + 0.1f * press + 0.05f * spring + 0.12f * (1.0f - ready), n = (flute ? 198.0f : 186.0f) * (0.75f + 0.4f * size), wide = 0.75f + 0.4f * size;
        way = {cosf(angle), sinf(angle)};
        const Dot mouth{face.x + (flute ? 36.0f : 48.0f), face.y + 43.0f}, low{mouth.x + 3.0f, mouth.y + 21.0f};
        Dot a = along(low, mouth, ready);
        a.y += sink;
        const Dot end = off(a, way, n);
        limb(cv, a, end, flute ? 5.4f * wide : 3.6f, (flute ? 5.4f : 8.0f) * wide, wood);
        if (!flute) limb(cv, off(a, way, 0.86f * n), end, 6.0f * wide, 19.0f * wide, wood);
        line(cv, off(a, {way.x, way.y}, 6.0f), off(end, way, -6.0f), shine);
        const float lift = 9.0f * m.stroke;
        const Dot across{-way.y, way.x};
        stop = off(a, way, (0.72f - 0.2f * tune) * n + at);
        const Dot near = off(a, way, (0.42f - 0.12f * tune) * n + at);
        arm(cv, shoulder, along(off(near, across, 4.0f - lift), rest, dropped), 14.0f);
        // the breath: a soft band of light that carries the sound away. A flute's is one round wave, a reed's has its buzz on it
        const int x0 = nearest(end.x) / kPx * kPx + 9, cols = (kLeft + kWide - x0) / kPx;
        if (loud > 0.03f && dropped < 0.1f && cols > 2) {
            int16_t *const lo = gColumns.a, *const hi = gColumns.b;
            const float wave = 2.0f * kPi / (174.0f - 96.0f * tune), run = 2.0f * kPi * (float)(ms % 1100u) / 1100.0f, tall = (12.0f + 24.0f * press) * loud * (1.0f + 0.05f * rock * shake), thick = 2.5f + (flute ? 7.5f : 6.0f) * loud;
            for (int soft = 1; soft >= 0; --soft) {   // its edge, then its heart
                float was = end.y;
                for (int i = 0; i < cols; ++i) {
                    const float x = (float)(i * kPx), a1 = wave * x - run, s = flute ? sinf(a1) : 0.8f * sinf(a1) + (0.2f + 0.3f * press) * sinf(3.0f * a1), y = end.y + 30.0f * way.y * (1.0f - expf(-x / 60.0f)) + (tall * s + rock * sinf(0.09f * x - 4.0f * shake) * loud) * (x < 60.0f ? x / 60.0f : 1.0f);
                    const float half = thick * (soft ? 1.0f : 0.5f) * fminf(1.0f, 0.05f * (float)(cols - i));
                    lo[i] = (int16_t)nearest(fminf(y, was) - half), hi[i] = (int16_t)nearest(fmaxf(y, was) + half);
                    was = y;
                }
                cv.columns(x0, lo, hi, kFlat, cols, soft ? 0xd87830 : kPale, kPale, kPx, nearest((soft ? 110.0f : 220.0f) * (0.4f + 0.6f * loud)));
            }
        }
        from = end;
    }
    arm(cv, shoulder, along(stop, rest, dropped), hand == bw::kBow ? 14.0f : 16.0f, quick);
    if (dropped < 0.1f) {
        // the hand's shadow: blurred by a shake, and the trail of a slide
        const float reach = 6.0f + 45.0f * part(bw::VIBRATO), slides = fmaxf(seen, fabsf(slid) / 42.0f * loud), trail = (slid < 0.0f ? -1.0f : 1.0f) * (v[bw::GLIDE] > 0 ? 12.0f + 18.0f * turns((float)v[bw::GLIDE]) : 0.0f);
        limb(cv, off(stop, way, -reach), off(stop, way, reach), 5.0f + 0.2f * rock, 7.0f + 0.2f * rock, kSkin, nearest((60.0f + 90.0f * part(bw::VIBRATO)) * fmaxf(seen, loud) * fminf(9.0f * rock, 1.0f)));
        limb(cv, stop, off(stop, way, -trail), 8.0f, 3.0f, kSkin, nearest(150.0f * slides));
    }
    draw(cv, cast, kHeads[m.heard > 0.0f ? 0 : 1], nearest(face.x), nearest(face.y), lane, lane);
    // the motes: each drifts up through the light and is gone
    for (int k = 0; k < kMotes; ++k) {
        const float there = 0.0395f * (float)v[bw::AIR] + 0.3f - (float)k;
        if (there <= 0.0f) break;
        const float rise = (float)((ms + 2080u + 2990u * (uint32_t)k) % 5200u) / 5200.0f;
        const int wide = k % 5 ? 3 : 6;
        cv.fill(nearest(from.x + 30.0f * rise) + k * 37 % 120 - 60, nearest(from.y - 180.0f * rise) + k * 29 % 60 - 24, wide, wide, k % 4 ? 0xfff4c8 : blend(lane, 0xffffff, 0.6f), nearest(230.0f * sinf(kPi * rise) * (there < 1.0f ? there : 1.0f)));
    }
    curtain(cv, env, m, loud);
    if (dim > 0.0f) cv.fill(kLeft, kTop, kWide, kTall, 0x2c0c1c, nearest(196.0f * dim));
    cv.popClip();

    // Tiny: the tail curls through a long note, an ear turns as one breaks a quiet, and when all has been still a while Tiny looks round
    const uint32_t edge = blend(0xffe0a0, 0x94503c, 0.15f + 0.85f * bright);
    const float curl = 2.0f * m.heard * (float)(m.past[0] < 1500 ? m.past[0] : 1500) / 1500.0f;
    draw(cv, cast, m.heard <= 0.0f ? kSees : m.heard < 1.0f ? kEars : kBacks[nearest(curl)], kCatX, kSill - 36 * kPx, lane, edge);
}

}  // namespace scenes
}  // namespace gfx

#endif
