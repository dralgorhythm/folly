// BOW's scene: the window next door. It stands open on a lamplit room, and in it is somebody who practises: a cello, a reed pipe, a flute. Tiny sits on
// the sill outside and listens.
//   HAND      what she plays
//   PRESS     how she leans on it: upright and light, or folded over it; the bow's stick bends to its hair, the breath swells
//   PLACE     where the bow crosses the string, from the bridge to the neck; how high the pipe is held
//   BRIGHT    the lamp, from an ember to all it has, in the room and on the wall round the window
//   AIR       how many motes rise in its light
//   VIBRATO   how far the hand rocks on the neck, blurred; the string swings the wider, a pipe's breath waves
//   SPEED     how quickly, and how wide the blur is
//   GLIDE     how far and how long the hand slides into a note, and the trail it leaves
//   VEL PRESS how far she throws herself into each hit; and how high she lifts the bow, or lowers the pipe, for the next one
//   TUNE      where the finger stops the string or the pipe
//   BODY      the wood, from thin and grey to deep and red, and how far it glows while it sounds
//   SIZE      from a child's cello to a double bass, from a whistle to a long pipe
//   ATTACK, DECAY, SUSTAIN, RELEASE  the curtain, which hangs at both sides of the window: its hem is lifted as high as the note is loud,
//             as slowly as it comes, is held there, and falls again. A note is a breath of wind that runs along it
// Each note turns the bow round (Moves::stroke). In a rest the string is still, a pipe comes down, she looks up, and Tiny looks round at you.
// She is painted, in parts that hang together by their joints: a seat, three leans, and nineteen arms, of which the nearest to what the hand holds is taken. The bow, the strings and
// the pipes are drawn here. The place and its figures: tools/art/next_door.py.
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
constexpr Figure kCello = {1, 1, 90, 136}, kBacks[] = {{94, 64, 32, 36}, {128, 64, 32, 36}, {162, 64, 32, 36}}, kEars = {94, 102, 32, 36}, kSees = {128, 102, 32, 36};
// She is painted in parts (tools/art/people.py): each hangs by its joint, in art pixels from its window's corner, and an arm has a hand
struct Part { Figure f; float x, y; };
struct Arm { Figure f; float x, y, handX, handY; };   // the hand, from the joint
constexpr Part kSeat = {{94, 1, 53, 61}, 19.1f, 28.8f}, kLeans[] = {{{200, 1, 31, 69}, 10.1f, 60.8f}, {{232, 1, 37, 68}, 9.1f, 59.8f}, {{270, 1, 44, 65}, 9.1f, 56.8f}};
constexpr Figure kLooksUp = {149, 1, 7, 3};
constexpr float kLeanEach = 0.15f;   // radians, from one lean to the next
constexpr Arm kBows[] = {{{1, 139, 26, 38}, 14.6f, 5.0f, 8.0f, 29.0f}, {{28, 139, 27, 38}, 12.6f, 5.0f, 10.5f, 29.0f}, {{56, 139, 28, 38}, 10.6f, 5.0f, 13.1f, 29.0f}, {{85, 139, 28, 38}, 8.6f, 5.0f, 15.7f, 29.0f}, {{114, 139, 28, 38}, 5.6f, 5.0f, 18.2f, 29.0f}, {{143, 139, 30, 38}, 5.6f, 5.0f, 20.8f, 29.0f}, {{174, 139, 33, 38}, 5.6f, 5.0f, 23.4f, 29.0f}, {{208, 139, 35, 38}, 5.6f, 5.0f, 26.0f, 29.0f}};
constexpr Arm kStops[] = {{{238, 71, 31, 30}, 5.2f, 18.0f, 19.9f, -14.0f}, {{200, 102, 32, 33}, 5.2f, 28.0f, 17.0f, -24.0f}, {{278, 102, 27, 43}, 5.2f, 38.0f, 14.1f, -34.0f}};   // the finger's, up the neck
constexpr Arm kNearPipe[] = {{{149, 5, 47, 26}, 5.6f, 21.0f, 37.4f, -16.9f}, {{149, 32, 47, 21}, 5.6f, 15.0f, 37.3f, -11.0f}, {{233, 102, 44, 22}, 5.6f, 8.0f, 35.0f, -4.1f}, {{274, 146, 40, 25}, 5.6f, 5.0f, 30.4f, 1.6f}}, kFarPipe[] = {{{162, 102, 32, 30}, 5.2f, 20.0f, 16.9f, -16.1f}, {{200, 71, 30, 30}, 5.2f, 14.0f, 15.8f, -10.3f}, {{270, 68, 26, 30}, 5.2f, 10.0f, 12.3f, -5.8f}};   // from a flute held up to a reed held down
constexpr Arm kInLap = {{245, 139, 28, 39}, 12.2f, 5.0f, 12.0f, 30.0f};
constexpr int kSpikeX = 73, kSpikeY = 128;   // where the cello stands, in its figure
constexpr float kLargest = 1.24f, kTiltSin = 0.2924f, kTiltCos = 0.9563f;
constexpr uint32_t kBreath = 0xfce098, kSkin = 0xf0b090, kWool = 0x449c9c, kLitWool = 0x94d4bc, kDark = 0x281820;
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
void draw(Canvas& cv, const Backdrop& cast, const Figure& f, int x, int y, uint32_t c, uint32_t lit, int size = 256, int alpha = 255) {
    cv.figure(x / kPx * kPx, y / kPx * kPx, f.w, f.h, cast, f.x, f.y, c, lit, 0, alpha, 0, 0, size);
}

// A part of her, by its joint
void hang(Canvas& cv, const Backdrop& cast, const Figure& f, float x, float y, Dot at, uint32_t wool = kWool, uint32_t lit = kLitWool) { draw(cv, cast, f, nearest(at.x / kPx - x) * kPx, nearest(at.y / kPx - y) * kPx, wool, lit); }
// Her upper half, bent to any lean between the painted ones: each row goes over by whole art pixels, none at the seat, most at the head, which goes over in one piece. `more`: radians
// from the painted lean to this one
void bent(Canvas& cv, const Backdrop& cast, const Part& p, Dot at, float more) {
    const auto over = [&](int row) { const float up = p.y - (float)row; return nearest(more * (up > 30.0f ? 40.0f : up > 0.0f ? up : 0.0f)); };
    for (int from = 0, to; from < p.f.h; from = to) {
        for (to = from + 1; to < p.f.h && over(to) == over(from);) ++to;
        hang(cv, cast, {p.f.x, (int16_t)(p.f.y + from), p.f.w, (int16_t)(to - from)}, p.x - (float)over(from), p.y - (float)from, at);
    }
}
// An arm from a shoulder, its hand as near to a place as it goes: the painted one that comes nearest, slid by what is left, but never off its shoulder
struct Hold {
    const Arm* arm;
    Dot hand;
};
float within(float v, float most) { return fmaxf(-most, fminf(v, most)); }
template <int N>
Hold hold(const Arm (&arms)[N], Dot shoulder, Dot about, Dot want, float slides) {   // `about`: the place without what shakes, or a rocking hand would change arms; `slides`: art pixels
    const Arm* best = arms;
    float least = 1e9f;
    for (const Arm& a : arms) {
        const float dx = shoulder.x + a.handX * kPx - about.x, dy = shoulder.y + a.handY * kPx - about.y, d = dx * dx + dy * dy;
        if (d < least) least = d, best = &a;
    }
    const Dot own{shoulder.x + best->handX * kPx, shoulder.y + best->handY * kPx};
    return {best, {own.x + within(want.x - own.x, slides * kPx), own.y + within(want.y - own.y, slides * kPx)}};
}
void draw(Canvas& cv, const Backdrop& cast, const Hold& h, uint32_t wool = kWool, uint32_t lit = kLitWool) { hang(cv, cast, h.arm->f, h.arm->x + h.arm->handX, h.arm->y + h.arm->handY, h.hand, wool, lit); }
// ... only its hand, for what the arm lies behind
void fingers(Canvas& cv, const Backdrop& cast, const Hold& h) {
    const int x = nearest(h.arm->x + h.arm->handX) - 4, y = nearest(h.arm->y + h.arm->handY) - 4, top = y < 0 ? -y : 0;
    hang(cv, cast, {(int16_t)(h.arm->f.x + x), (int16_t)(h.arm->f.y + y + top), 9, (int16_t)(5 - top)}, h.arm->x + h.arm->handX - (float)x, h.arm->y + h.arm->handY - (float)(y + top), h.hand);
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
    const uint32_t wood = mix(0xf08038, blend(0x8c2418, 0xc49c68, body), glow), shine = blend(0xf89058, 0xf8dca8, body);
    const float sink = 300.0f * dropped;
    // she leans from the hip
    const float give = part(bw::VEL_PRESS), thrust = give * m.heard * ringing(m, 60.0f, 220.0f), lean = 0.09f * thrust + (0.27f * press + 0.04f * give) * (0.55f + 0.45f * ready) + 0.04f * spring + 0.022f * loud * m.stroke;   // (she sits up in a rest, and goes with each stroke)
    const int nearby = nearest(lean / kLeanEach), pose = nearby < 0 ? 0 : nearby > 2 ? 2 : nearby;   // count-ok: kLeans
    const float cs = cosf(lean), sn = sinf(lean);
    constexpr Dot kHip{354, 360};
    auto leant = [&](float x, float y) { return Dot{kHip.x + kPx * (x * cs - y * sn), kHip.y + kPx * (x * sn + y * cs)}; };   // art pixels from her hip
    const Dot nearer = leant(-2.6f, -25.8f), farther = leant(9.1f, -26.8f), lips = leant(14.0f, -40.0f);

    // the finger: where TUNE stops the string, sliding in by GLIDE, rocking by VIBRATO and SPEED
    const Dot idle{nearer.x + kBows[0].handX * kPx, nearer.y + kBows[0].handY * kPx};   // where the near hand lies while what she plays is changed, and the far one:
    const Hold inLap{&kInLap, {farther.x + kInLap.handX * kPx, farther.y + kInLap.handY * kPx}};
    const float slid = (m.quick.n & 1 ? 30.0f : -30.0f) * expf(-3.0f * (float)m.past[0] / (1.0f + (float)v[bw::GLIDE])), seen = 0.6f * (1.0f - m.heard);   // (what a knob does to a note shows in a rest too)
    const float rock = 24.0f * part(bw::VIBRATO), shake = loud * swung(m, Lfo::Sine, 0.01f * (float)v[bw::SPEED]), at = slid + rock * (shake + seen), quick = 0.34f * logf(0.02f * (float)v[bw::SPEED]);   // quick: 0..1
    const uint32_t gut = blend(blend(lane, 0xfff0d8, 0.5f), 0xe0c0a0, 0.55f + 0.45f * loud);
    // the cello stands between her knees; a pipe goes over all but her hands
    round(cv, 510, 414, 48.0f + 96.0f * body, 6.0f + 15.0f * body, 0xff8038, nearest((50.0f + 60.0f * loud) * (0.5f + 0.5f * body)));   // the floor shines under the wood
    auto her = [&] {
        hang(cv, cast, kSeat.f, kSeat.x, kSeat.y, kHip);
        const float more = lean - kLeanEach * (float)pose;
        bent(cv, cast, kLeans[pose], kHip, more);
        if (m.heard <= 0.0f && !pose) hang(cv, cast, kLooksUp, kLeans[0].x - 21.0f - (float)nearest(more * (kLeans[0].y - 17.0f)), kLeans[0].y - 16.0f, kHip);
    };
    Dot from;       // where the motes rise
    Dot stop, way;  // the finger, and which way the neck or the pipe runs from it
    auto moved = [&] {   // what the finger's hand has moved through, along the neck or the pipe and clear of her sleeve: GLIDE's trail, then VIBRATO's blur
        const float slides = fmaxf(seen, fabsf(slid) / 30.0f * loud), trail = v[bw::GLIDE] > 0 ? 12.0f + 26.0f * turns((float)v[bw::GLIDE]) : 0.0f;
        limb(cv, stop, off(stop, way, trail), 8.0f, 3.0f, kSkin, nearest(150.0f * slides));
        for (int k = 1; k < 7; ++k) {   // count-ok: each fainter; a quick hand's reach wider
            const float far = 0.167f * (float)k;
            const Dot d = off(stop, way, (4.0f + 1.4f * rock + 52.0f * quick) * far);
            limb(cv, d, d, 9.0f - 3.0f * far, 9.0f - 3.0f * far, kSkin, nearest((110.0f - 60.0f * far) * fmaxf(seen, loud) * fminf(rock, 1.0f)));
        }
    };
    if (hand == bw::kBow) {
        const float k = 0.80f + 0.44f * size, px = 3.0f * k;
        const Dot spike{504.0f + 24.0f * press, 420.0f + sink};
        auto on = [&](float x, float y) { return Dot{spike.x + (x * kTiltCos - y * kTiltSin) * px, spike.y - (x * kTiltSin + y * kTiltCos) * px}; };   // up the cello from its spike, y; across it, x
        const int part256 = nearest(256.0f * k / kLargest);
        way = {-kTiltSin, -kTiltCos};
        const float highest = fminf(86.0f, 246.0f / px), lowest = fmaxf(0.78f * highest, (420.0f - farther.y + 36.0f) / (px * kTiltCos));   // as far down as her arm goes
        const Dot held = on(1.0f, between(highest, lowest, tune));
        stop = off(held, way, at);
        const Hold left = dropped > 0.3f ? inLap : hold(kStops, farther, off(held, way, slid), stop, 3.0f);
        draw(cv, cast, left);   // her arm goes round behind the cello, and only the hand comes over the neck
        draw(cv, cast, kCello, nearest(spike.x) - kSpikeX * kPx * part256 / 256, nearest(spike.y) - kSpikeY * kPx * part256 / 256, wood, shine, part256);
        // the string: two straight lines from the finger to the bridge, and the corner between them that runs round while the note sounds
        const Dot bridge = on(0.0f, 20.0f), cross = on(-0.6f - 1.6f * press, 22.0f + 12.0f * place);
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
        if (left.arm != &kInLap) fingers(cv, cast, left);
        her();
        // the bow, from her hand over the string. The hand goes along it as far as the arm lets it
        const Dot mid{nearer.x + 51.0f, nearer.y + 87.0f - 9.0f * place}, went{mid.x + 27.0f * m.stroke, mid.y - 9.0f * place * m.stroke}, drawn = along(went, idle, dropped);
        const Hold right = hold(kBows, nearer, drawn, drawn, 3.0f);
        const Dot frog{right.hand.x, right.hand.y + 6.0f};
        const float far = sqrtf((cross.x - frog.x) * (cross.x - frog.x) + (cross.y - frog.y) * (cross.y - frog.y));
        const Dot kBow{(cross.x - frog.x) / far, (cross.y - frog.y) / far - 0.16f * give * (1.0f - ready)}, over{kBow.y, -kBow.x}, tip = off(frog, kBow, 198.0f);
        const Dot middle = off(off(frog, kBow, 99.0f), over, 15.0f - 12.0f * press);
        const float hair = 0.9f + 1.6f * give + 0.5f * thrust;
        limb(cv, frog, cross, hair, hair, 0xfff0d0);
        limb(cv, cross, tip, hair, 0.9f, 0xfff0d0);
        const Dot heel = off(frog, over, 9.0f);
        limb(cv, heel, middle, 3.0f, 2.4f, kDark);
        limb(cv, middle, off(tip, over, 6.0f), 2.4f, 2.4f, kDark);
        limb(cv, heel, frog, 5.0f, 5.0f, kDark);
        limb(cv, off(tip, over, 7.0f), tip, 2.4f, 1.5f, kDark);
        from = cross;
        draw(cv, cast, right);
        if (dropped < 0.1f) moved();
    } else {
        const bool flute = hand == bw::kFlute;
        const float angle = (flute ? 0.24f - 0.38f * place : 1.0f - 0.6f * place) + 0.15f * press + 0.05f * spring + (0.1f + 0.2f * give) * (1.0f - ready), n = (flute ? 174.0f : 159.0f) * (0.75f + 0.4f * size), wide = 0.75f + 0.4f * size;
        way = {cosf(angle), sinf(angle)};
        const Dot chest{lips.x + 3.0f, lips.y + 12.0f};   // where it waits in a rest, still in both hands; as the instrument is changed it goes to her lap in one
        const bool plays = dropped < 0.3f;
        Dot a = plays ? along(chest, lips, ready) : off(idle, way, -9.0f);
        a.y += sink;
        const Dot end = off(a, way, n), across{-way.y, way.x};
        const Dot held = off(a, way, 39.0f - 6.0f * tune), second = off(off(a, way, 66.0f - 6.0f * tune), across, -3.0f * m.stroke);
        stop = off(second, way, 0.4f * at);
        const Hold far = plays ? hold(kFarPipe, farther, held, held, 4.0f) : inLap, close = plays ? hold(kNearPipe, nearer, second, stop, 4.0f) : Hold{kBows, idle};
        draw(cv, cast, far, 0x286468, 0x347c7c);   // in the shade of the near one, or two sleeves read as one
        her();
        const uint32_t dark = mix(0x30141c, wood, 120);
        limb(cv, off(a, way, 12.0f), end, flute ? 5.0f * wide : 4.0f, (flute ? 5.4f : 7.0f) * wide, dark);
        if (!flute) limb(cv, off(a, way, 0.86f * n), end, 6.0f * wide, 18.0f * wide, dark);
        line(cv, off(off(a, way, 15.0f), across, -3.0f), off(off(end, way, -6.0f), across, -4.0f * wide), shine);
        if (plays) fingers(cv, cast, far);
        draw(cv, cast, close);
        if (plays) moved();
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
