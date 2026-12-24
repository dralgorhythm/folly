// BOW's scene: the window next door. The blind is down, the lamp is on, and on the paper is the shadow of somebody who practises: a cello, a reed pipe, a
// flute. Tiny sits on the sill outside and listens.
//   HAND      what they play
//   PRESS     how they lean on it: upright and light, or folded over it with the chin on the chest; the bow's stick bends to its hair, the breath swells
//   PLACE     where the bow crosses the string, from the bridge to the neck; how high the pipe is held
//   BRIGHT    the lamp, from an ember to all it has, on the paper and on the wall round the window
//   AIR       the motes that rise in its light
//   VIBRATO   how far the hand rocks on the neck, SPEED how closely: a ripple of light off the finger or on the breath, and the finger itself while a note sounds
//   GLIDE     how far and how long the hand slides into a note, and the streak it leaves
//   VEL PRESS how wide the bow's hair lies, wider on each hit; on a pipe the cheek fills
//   TUNE      where the finger stops the string or the pipe
//   SIZE      from a child's cello to a double bass, from a whistle to a long pipe
//   BODY      how deep the wood's colour is, and how far its soft second shadow stands out from it
//   ATTACK, DECAY, SUSTAIN, RELEASE  the rose that grows over the window: up, down, along and down, a flower at each of the times, and a glint that a note sends along it
// Each note turns the bow round (Moves::stroke). In a rest the string is still, a pipe comes down to the lap, the head bows, and Tiny looks round at you.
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

// Where tools/art/next_door.py paints the blind, in page pixels, and its figures.
constexpr int kLeft = 240, kTop = 63, kWide = 480, kTall = 363, kSill = 444, kCatX = 651;
constexpr Figure kCello = {1, 1, 90, 136}, kChair = {94, 1, 70, 60}, kBacks[] = {{94, 64, 32, 36}, {128, 64, 32, 36}, {162, 64, 32, 36}}, kEars = {94, 102, 32, 36}, kSees = {128, 102, 32, 36};
constexpr int kSpikeX = 73, kSpikeY = 128;   // where the cello stands, in its figure
constexpr float kLargest = 1.24f, kTiltSin = 0.2924f, kTiltCos = 0.9563f;
constexpr uint32_t kLamp = 0xffe4a8, kPale = 0xfffae4, kRose = 0xd85c78;
constexpr int kMotes = 12;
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
            const float in = r * r - off * off, half = in > 2.25f ? sqrtf(in) : 1.5f;
            const int top = nearest(y - half), foot = nearest(y + half);
            if (top < lo[i]) lo[i] = (int16_t)top;
            if (foot > hi[i]) hi[i] = (int16_t)foot;
        }
    }
    for (int i = 0; i < n; ++i) if (hi[i] < lo[i]) lo[i] = hi[i] = 0;
    cv.columns(from * kPx, lo, hi, kFlat, n, c, c, kPx, alpha);
}
__attribute__((noinline)) void line(Canvas& cv, Dot a, Dot b, uint32_t c, int alpha = 255) { limb(cv, a, b, 1.5f, 1.5f, c, alpha); }
// An arm, from the shoulder to the hand. Its elbow hangs below the two and never behind the back.
__attribute__((noinline)) void arm(Canvas& cv, Dot from, Dot to, float thick, uint32_t c) {
    const float dx = to.x - from.x, dy = to.y - from.y, bend = 66.0f - 0.36f * sqrtf(dx * dx + dy * dy);
    const Dot elbow{(from.x + to.x) * 0.5f + 6.0f, (from.y + to.y) * 0.5f + (bend > 3.0f ? bend : 3.0f)};
    limb(cv, from, elbow, thick, 0.75f * thick, c);
    limb(cv, elbow, to, 0.75f * thick, 0.5f * thick, c);
}
void draw(Canvas& cv, const Backdrop& cast, const Figure& f, int x, int y, uint32_t c, uint32_t lit, int size = 256, int alpha = 255) {
    cv.figure(x, y, f.w, f.h, cast, f.x, f.y, c, lit, 0, alpha, 0, 0, size);
}

// The rose over the window: ATTACK, DECAY, SUSTAIN and RELEASE. Its corners are EnvelopeLine's, between the pixels: a click of a time is less than one.
void rose(Canvas& cv, const Envelope& env, const Moves& m, float loud, float bright) {
    constexpr float kFoot = kTop + 78, kTopmost = kTop + 9, kHold = 58.0f, kScale = 9.6f;
    const float ms[] = {(float)env.attack, (float)env.decay, (float)env.release}, rest = 0.001f * (float)env.sustain, held = kFoot - rest * (kFoot - kTopmost - 6.0f);
    Dot at[] = {{kLeft + 6, kFoot}, {0, kTopmost}, {0, held}, {0, held}, {0, kFoot}};
    at[1].x = at[0].x + 9.0f + kScale * root4(ms[0]);
    at[2].x = at[1].x + 12.0f + kScale * root4(ms[1]);
    at[3].x = at[2].x + kHold * (1.0f + rest);
    at[4].x = at[3].x + 12.0f + kScale * root4(ms[2]);
    auto stem = [&](float x) {   // its height at x, rounded off at the corners as a stem is
        int s = 0;
        while (s < 3 && x > at[s + 1].x) ++s;
        const float u = (x - at[s].x) / (at[s + 1].x - at[s].x);
        return between(at[s].y, at[s + 1].y, u * u * (3.0f - 2.0f * u));
    };
    const uint32_t leaf = blend(0x3c5c48, 0x1c3038, bright);
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    int n = 0;
    for (float x = at[0].x; x <= at[4].x && n < kWaveCols; x += kPx, ++n) {
        const float y = stem(x), next = stem(x + kPx < at[4].x ? x + kPx : at[4].x);
        lo[n] = (int16_t)nearest(fminf(y, next) - 1.0f), hi[n] = (int16_t)nearest(fmaxf(y, next) + 4.0f);
    }
    cv.columns(kLeft + 6, lo, hi, kFlat, n, leaf, leaf, kPx);
    for (int i = 4, k = 0; i < n - 2; i += 7, ++k) cv.fill(kLeft + 3 * i, nearest(stem((float)(kLeft + 6 + 3 * i))) + (k & 1 ? 3 : -8), k % 3 ? 9 : 12, 6, leaf);
    for (int k = 0; k < 3; ++k) {   // count-ok: the three times
        const Dot d = at[k == 2 ? 4 : k + 1];
        const float open = loud * ringing(m, 60.0f, 500.0f, k == 0 ? ms[0] : k == 1 ? ms[0] + ms[1] : 0.0f);
        const int r = 6 + nearest(3.0f * open), x = nearest(d.x + 4.0f * sinf(3.0f * turns(ms[k]))), y = nearest(d.y + 3.0f * cosf(3.0f * turns(ms[k])));
        cv.fill(x - r, y - r, 2 * r, 2 * r, blend(kRose, 0x702c4c, 0.35f + 0.65f * bright), 255, 4);
        cv.fill(x - 3, y - 3, 6, 6, blend(0xffd0b8, kRose, 0.3f + 0.7f * open));
    }
    const float age = (float)m.past[0];   // the note runs along it, up and down to SUSTAIN
    if (loud > 0.05f && age < ms[0] + ms[1]) {
        const float x = age < ms[0] ? between(at[0].x, at[1].x, age / ms[0]) : between(at[1].x, at[2].x, (age - ms[0]) / ms[1]);
        cv.fill(nearest(x) - 6, nearest(stem(x)) - 6, 12, 12, 0xfff4c8, nearest(255.0f * loud), 6);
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
    // what they play goes down behind the sill, and the next comes up
    const float gone = in.swap.part(bw::HAND), away = gone < 0.5f ? 2.0f * gone : 2.0f - 2.0f * gone;
    const int hand = gone < 0.5f ? in.swap.was : v[bw::HAND];
    const float spring = turn.spring() * (gone < 1.0f || in.swap.ms < 600 ? 0.3f : 1.0f);
    const float dropped = away * away * (3.0f - 2.0f * away), ready = m.heard * m.heard * (3.0f - 2.0f * m.heard);   // dropped: both hands are in the lap; ready: a pipe is at the mouth

    // the lamp: on the wall, on the sill, and through the paper
    const uint32_t warm = blend(0xffa050, 0x9c3428, bright);
    cv.stroke(kLeft - 45, kTop - 42, kWide + 90, kTall + 78, 27, warm, false, nearest(6.0f + 42.0f * bright));
    cv.fill(kLeft - 36, 429, kWide + 72, 6, blend(kLamp, 0x8c4444, bright));
    cv.fill(kLeft, kTop, kWide, kTall, blend(0xe05000, 0x582018, bright * (2.0f - bright)), nearest(238.0f * (1.0f - bright) * (1.0f + 0.3f * bright)));
    cv.fill(478, 420, 3, 18, 0x3c2030);
    cv.fill(475, 438, 9, 9, blend(kLamp, 0x5a4c74, 0.3f + 0.5f * bright), 255, 3);

    cv.pushClip(kLeft, kTop, kWide, kTall);
    const uint32_t dark = blend(0x3c1a1c, 0x140814, bright), wood = blend(blend(0x5c1c14, 0x8c5424, body), 0x240c14, 0.1f + 0.8f * bright), shine = blend(0xffd890, 0x8c3c20, bright);
    const float sink = 300.0f * dropped, breath = 2.0f * swaying(ms, 3600);
    // the player leans from the hip; the head tips down and never goes behind the cello's neck
    const float give = part(bw::VEL_PRESS), thrust = give * m.heard * ringing(m, 60.0f, 220.0f), lean = 0.02f + 0.10f * thrust + 0.33f * press + 0.04f * give + 0.05f * spring + 0.03f * loud * swaying(ms, 2300), cs = cosf(lean), sn = sinf(lean);
    constexpr Dot kHip{336, 360};
    auto leant = [&](float x, float y) { x -= kHip.x; y -= kHip.y; return Dot{kHip.x + x * cs - y * sn, kHip.y + x * sn + y * cs}; };
    const Dot chest = leant(336, 240), neck = leant(342, 200 + breath), shoulder = leant(339, 222 + breath);
    const float nod = 9.0f * (1.0f - ready) + 12.0f * press;
    const Dot head{neck.x + 9.0f - 9.0f * press, neck.y - 42.0f + nod};

    const Dot rest{402, 330};
    // the finger: where TUNE stops the string, sliding in by GLIDE, rocking by VIBRATO and SPEED
    const float slid = (m.quick.n & 1 ? 42.0f : -42.0f) * expf(-3.0f * (float)m.past[0] / (1.0f + (float)v[bw::GLIDE]));
    const float rock = 30.0f * part(bw::VIBRATO), shake = loud * swung(m, Lfo::Sine, 0.01f * (float)v[bw::SPEED]), at = slid + rock * shake;
    const float streak = 2.0f + 18.0f * turns((float)v[bw::GLIDE]);
    const uint32_t gut = blend(blend(lane, 0xfff0d8, 0.5f), 0xb89080, 0.55f + 0.45f * loud);
    // the tremble of a shake, a ripple `x` pixels off: it leaves the finger, or rides on a pipe's breath
    const float shiver = 0.047f + 0.00025f * (float)v[bw::SPEED];
    auto ripple = [&](float x) { return 18.0f * part(bw::VIBRATO) * (1.0f + 0.4f * shake) * sinf(shiver * x - 3.0f * shake); };
    const uint32_t rim = blend(0xa84c18, kPale, fmaxf(0.0f, 1.6f * bright - 0.6f));   // ... edged, for by a bright lamp the paper is as pale
    Dot from;       // where the motes rise
    Dot stop, way;  // the finger, and which way the neck or the pipe runs from it
    if (hand == bw::kBow) {
        const float k = 0.72f + 0.52f * size, px = 3.0f * k;
        const Dot spike{513.0f + 15.0f * press, 417.0f + sink};
        auto on = [&](float x, float y) { return Dot{spike.x + (x * kTiltCos - y * kTiltSin) * px, spike.y - (x * kTiltSin + y * kTiltCos) * px}; };   // up the cello from its spike, y; across it, x
        const int part256 = nearest(256.0f * k / kLargest);
        const float grown = 1.0f + (0.42f + 0.04f * loud) * body, bigger = (float)part256 * grown;   // BODY: the soft second shadow a full body throws, and it hums
        const Dot waist = on(0.0f, 30.0f);
        draw(cv, cast, kCello, nearest(waist.x + 27.0f * body - (waist.x - spike.x + kSpikeX * kPx * k / kLargest) * grown), nearest(waist.y - (waist.y - spike.y + kSpikeY * kPx * k / kLargest) * grown), wood, wood, nearest(bigger), 76);
        draw(cv, cast, kCello, nearest(spike.x) - kSpikeX * kPx * part256 / 256, nearest(spike.y) - kSpikeY * kPx * part256 / 256, wood, shine, part256);
        way = {-kTiltSin, -kTiltCos};
        const float high = 86.0f - 26.0f * tune;
        stop = on(1.0f, high);
        stop = off(stop, way, at);
        arm(cv, shoulder, along(stop, rest, dropped), 11.0f, dark);
        // the string: two straight lines from the finger to the bridge, and the corner between them that runs round while the note sounds
        const Dot bridge = on(0.0f, 20.0f), cross = on(-0.6f - 1.6f * press, 22.0f + 20.0f * place);
        const uint32_t lap_ = (uint32_t)(760.0f - 380.0f * tune);
        const float phase = 2.0f * (float)(ms % lap_) / (float)lap_, corner = phase < 1.0f ? phase : 2.0f - phase, bulge = (phase < 1.0f ? 40.0f : -40.0f) * corner * (1.0f - corner) * loud;
        Dot kink = along(stop, bridge, corner), other = kink;
        kink.x += bulge; other.x -= bulge;
        line(cv, on(0.0f, 91.0f), stop, blend(gut, wood, 0.5f));
        for (int now = loud > 0.05f ? 0 : 1; now < 2; ++now) {   // count-ok: where it was, faint, and where it is
            const Dot& d = now ? kink : other;
            line(cv, stop, d, now ? gut : lane, now ? 255 : 110);
            line(cv, d, bridge, now ? gut : lane, now ? 255 : 110);
        }
        // the bow
        const float hold = 84.0f + 54.0f * m.stroke;
        const Dot kBow{1.0f, -0.12f}, frog = off(cross, kBow, -hold), tip = off(frog, kBow, 198.0f);
        const Dot middle{frog.x + 99.0f, frog.y - 27.0f + 12.0f * press};
        const uint32_t hairs = blend(0xfff0d0, 0xa87860, 0.2f + 0.8f * bright);
        const float hair = 1.8f + 4.0f * give + 3.0f * thrust;
        limb(cv, frog, cross, hair, hair, hairs);
        limb(cv, cross, tip, hair, 1.5f, hairs);
        const Dot heel{frog.x, frog.y - 12.0f};
        limb(cv, heel, middle, 3.0f, 2.4f, dark);
        limb(cv, middle, {tip.x, tip.y - 6.0f}, 2.4f, 2.4f, dark);
        limb(cv, heel, frog, 4.0f, 4.0f, dark);
        arm(cv, shoulder, along(heel, rest, dropped), 13.0f, dark);
        if (v[bw::VIBRATO] > 0 && dropped < 0.1f) {
            constexpr int kReach = 126;
            int16_t* const ys = gColumns.a;
            for (int i = 0; i < kReach; ++i) ys[i] = (int16_t)nearest(stop.y - 9.0f + ripple((float)(i / kPx * kPx)) * (1.0f - (float)i / (float)kReach));
            if (bright > 0.6f) cv.curve(nearest(stop.x) + 15, ys, kReach, 9, rim);
            cv.curve(nearest(stop.x) + 15, ys, kReach, 3 + nearest(2.0f * part(bw::VIBRATO)), blend(kPale, warm, 0.45f + 0.3f * bright + 0.25f * loud));
        }
        from = cross;
    } else {
        const bool flute = hand == bw::kFlute;
        const float angle = (flute ? 0.24f - 0.45f * place : 1.0f - 0.6f * place) + 0.1f * press + 0.05f * spring + 0.12f * (1.0f - ready), n = (flute ? 198.0f : 186.0f) * (0.75f + 0.4f * size), wide = 0.75f + 0.4f * size;
        way = {cosf(angle), sinf(angle)};
        const Dot mouth{head.x + (flute ? 6.0f : 24.0f), head.y + 15.0f}, low{mouth.x + 3.0f, mouth.y + 21.0f};
        Dot a = along(low, mouth, ready);
        a.y += sink;
        const Dot end = off(a, way, n);
        constexpr Dot kFalls{0.5f, 1.0f};
        const float sunk = (30.0f + 6.0f * loud) * body;   // BODY: the soft second shadow a full pipe throws, and it hums
        limb(cv, off(a, kFalls, sunk), off(end, kFalls, sunk), 5.0f, (flute ? 7.0f : 14.0f) * wide, wood, 76);
        limb(cv, a, end, flute ? 5.4f * wide : 3.6f, (flute ? 5.4f : 8.0f) * wide, wood);
        line(cv, off(a, way, 9.0f), off(end, way, -9.0f), blend(shine, wood, 0.15f + 0.4f * body));
        if (!flute) limb(cv, off(a, way, 0.86f * n), end, 6.0f * wide, 19.0f * wide, wood);
        const float lift = 9.0f * m.stroke;
        const Dot across{-way.y, way.x};
        stop = off(a, way, (0.72f - 0.2f * tune) * n + at);
        const Dot near = off(a, way, (0.42f - 0.12f * tune) * n + at);
        arm(cv, shoulder, along(off(near, across, -lift), rest, dropped), 11.0f, dark);
        arm(cv, shoulder, along(off(stop, across, lift), rest, dropped), 13.0f, dark);
        // the breath: a soft band of light on the paper that carries the sound away. A flute's is one round wave, a reed's has its buzz on it
        const int x0 = nearest(end.x) / kPx * kPx + 9, cols = (kLeft + kWide - x0) / kPx;
        if ((loud > 0.03f || v[bw::VIBRATO] > 0) && dropped < 0.1f && cols > 2) {
            int16_t *const lo = gColumns.a, *const hi = gColumns.b;
            const float wave = 2.0f * kPi / (174.0f - 96.0f * tune), run = 2.0f * kPi * (float)(ms % 1100u) / 1100.0f, tall = (12.0f + 24.0f * press) * loud * (1.0f + 0.022f * rock * shake), thick = 2.5f + (flute ? 7.5f : 6.0f) * loud;
            for (int soft = 1; soft >= 0; --soft) {   // its edge, then its heart
                float was = end.y;
                for (int i = 0; i < cols; ++i) {
                    const float x = (float)(i * kPx), a1 = wave * x - run, s = flute ? sinf(a1) : 0.8f * sinf(a1) + (0.2f + 0.3f * press) * sinf(3.0f * a1), y = end.y + 30.0f * way.y * (1.0f - expf(-x / 60.0f)) + (tall * s + ripple(x) * (0.5f + 0.5f * (float)(cols - i) / (float)cols)) * (x < 60.0f ? x / 60.0f : 1.0f);
                    const float half = thick * (soft ? 1.0f : 0.5f) * (i < 6 ? 0.4f + 0.1f * (float)i : cols - i < 20 ? 0.05f * (float)(cols - i) : 1.0f);
                    lo[i] = (int16_t)nearest(fminf(y, was) - half), hi[i] = (int16_t)nearest(fmaxf(y, was) + half);
                    was = y;
                }
                cv.columns(x0, lo, hi, kFlat, cols, soft ? rim : kPale, soft ? rim : kPale, kPx, nearest((soft ? 90.0f + 60.0f * bright : 150.0f + 60.0f * bright) * (0.5f + 0.5f * loud)));
            }
        }
        from = end;
    }
    // GLIDE: the streak a slide leaves beside the neck
    if (v[bw::GLIDE] > 0 && dropped < 0.1f) {
        const Dot side = off(stop, {-way.y, way.x}, 16.0f);
        limb(cv, side, off(side, way, streak), 1.5f + 0.06f * streak, 1.5f, kPale, 130 + nearest(80.0f * loud));
    }
    if (dropped < 0.1f) round(cv, nearest(stop.x), nearest(stop.y), 9.0f, 9.0f, dark);

    // the chair, the legs, the back, and the head with its knot of hair
    draw(cv, cast, kChair, 267, 258, dark, shine);
    limb(cv, kHip, chest, 28.0f, 23.0f, dark);
    limb(cv, chest, neck, 23.0f, 11.0f, dark);
    limb(cv, neck, head, 10.0f, 12.0f, dark);
    round(cv, nearest(head.x), nearest(head.y), 21.0f, 22.0f, dark);
    round(cv, nearest(head.x - 27.0f - 3.0f * press), nearest(head.y - 18.0f), 13.0f, 13.0f, dark);
    limb(cv, {head.x + 12.0f, head.y + 3.0f}, {head.x + 25.0f, head.y + 3.0f + 6.0f * press}, 6.0f, 2.0f, dark);
    limb(cv, {head.x + 6.0f, head.y + 15.0f}, {head.x + 19.0f, head.y + 18.0f}, 9.0f, 4.0f, dark);
    if (hand != bw::kBow) {
        const float puff = 8.0f + 10.0f * give + 4.0f * thrust;
        round(cv, nearest(head.x + 13.0f), nearest(head.y + 12.0f), puff, puff, dark);
    }
    // the motes: each grows with a click, drifts up through the light and is gone
    for (int k = 0; k < kMotes; ++k) {
        const int s = (v[bw::AIR] / 8 + k) / kMotes;
        if (s == 0) continue;
        const float t = (float)(ms % 5200u) / 5200.0f + (float)(k * 5 % kMotes) / (float)kMotes, rise = t - floorf(t);
        cv.fill(nearest(from.x + 24.0f * rise) + k * 37 % 90 - 45, nearest(from.y - 150.0f * rise) + k * 29 % 36 - 12, s + 3, s + 3, k % 3 ? 0xfff4c8 : blend(lane, 0xffffff, 0.6f), nearest(220.0f * sinf(kPi * rise)), (s + 3) / 2);
    }
    rose(cv, env, m, loud, bright);
    cv.popClip();

    // Tiny: the tail curls through a long note, an ear turns as one breaks a quiet, and when all has been still a while Tiny looks round
    const uint32_t edge = blend(0xffe0a0, 0x94503c, 0.15f + 0.85f * bright);
    const float curl = 2.0f * m.heard * (float)(m.past[0] < 1500 ? m.past[0] : 1500) / 1500.0f;
    draw(cv, cast, m.heard <= 0.0f ? kSees : m.heard < 1.0f ? kEars : kBacks[nearest(curl)], kCatX, kSill - 36 * kPx, lane, edge);
}

}  // namespace scenes
}  // namespace gfx

#endif
