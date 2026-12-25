#include <initializer_list>

#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// AMP's place. From the back: the wall (the backdrop), Tiny on the sill, the room's sides, the fire, the smith, the iron on the anvil, the sparks.
// Smith and Tiny are figures of the cast.
namespace gfx::scenes {
namespace {

constexpr int kAcross = kWidth / kPx, kBench = 130, kTones = 3;               // count-ok: BASS, MID, TREBLE
constexpr int kHearthX = 104, kHearthFoot = 112, kHearthHalf = 37, kHearthTall = 54;   // as tools/art/forge.py has them
constexpr int kFrom = 10, kTo = kAcross - 10;                                 // the iron's ends
constexpr int kStrike = 125;                                                  // where on the iron the hammer lands
// The smith, from the hammer on her shoulder to the two blows (on thick iron, on thin). `at`: how far along the swing each is, as tools/art/forge.py has it
constexpr struct { float at; Figure f; int x, y; } kSmith[] = {
    {0.0f, {1, 1, 55, 78}, 156, 47}, {0.5f, {57, 1, 57, 91}, 154, 34}, {1.0f, {115, 1, 58, 99}, 154, 26},
    {1.25f, {174, 1, 66, 94}, 144, 31}, {1.4f, {241, 1, 76, 87}, 133, 38}, {1.6f, {1, 101, 90, 72}, 117, 58},
    {1.76f, {92, 101, 91, 71}, 115, 59}, {1.85f, {184, 101, 90, 71}, 115, 59},
};
constexpr int kPoses = sizeof kSmith / sizeof *kSmith, kBlows = kPoses - 2;   // count-ok: the last two
constexpr float kRests = 0.0f, kRaised = 1.0f, kFalls = 1.4f;                 // places on the swing
constexpr Figure kTiny = {284, 153, 27, 20};
constexpr int kFace[] = {114, 123};                                           // the row under its hammer's face in each blow
constexpr uint32_t kLitBrick = 0x945038, kLitStone = 0x9c8a84;                // what the fire lights: as the painter has them

struct Glide {
    Amp a;
    float thick[Heard::kSpan];
    int blow, lean;      // which of the two this one is, and how far she bends for it
    uint32_t sinceMs;
    float awake;         // 1 while she strikes; the fire burns down while she waits
};
Glide gGlide;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
void box(Canvas& cv, float x, float y, float w, float h, uint32_t c) { cv.fill(nearest(x * kPx), nearest(y * kPx), nearest(w * kPx), nearest(h * kPx), c); }

// What iron looks like, cold to white hot
uint32_t heat(float q) {
    static constexpr uint32_t kHeat[] = {0x4c4458, 0x7c2c34, 0xc8402c, 0xf07c30, 0xffc458, 0xfff4cc};
    const float at = unit(q) * 4.999f;
    return mix(kHeat[(int)at + 1], kHeat[(int)at], nearest(255.0f * (at - floorf(at))));
}

// Rows [lo, hi) of columns [x0, x1), from `edge` (a column's two rows). What is the same for every edge stands once
void put(int i, uint8_t pick, float lo, float hi) {
    const int a = nearest(lo) * kPx, b = nearest(hi) * kPx;
    gColumns.pick[i] = pick;
    gColumns.a[i] = (int16_t)a;
    gColumns.b[i] = (int16_t)(b > a ? b : a);
}
void send(Canvas& cv, int x0, int x1, uint32_t c, uint32_t seam) { cv.columns(x0 * kPx, gColumns.a, gColumns.b, gColumns.pick, x1 - x0, c, seam, kPx); }
template <class Edge>
void sheet(Canvas& cv, int x0, int x1, uint32_t c, uint32_t seam, Edge edge) {
    for (int x = x0; x < x1; ++x) {
        float lo, hi;
        const uint8_t pick = edge(x, lo, hi);
        put(x - x0, pick, lo, hi);
    }
    send(cv, x0, x1, c, seam);
}

// CAB: a small room is the wall before you; a large one has sides and a roof that run toward it
void room(Canvas& cv, float cab) {
    const float in = 42.0f * cab, roof = 2.0f + 28.0f * cab;   // at the most the window and the horseshoe are just whole
    const int left = nearest(in);
    constexpr uint32_t kBrick = 0x2c1e2c, kGap = 0x1a1420, kBeam = 0x38242a, kLitBeam = 0x7a5038;
    constexpr int kCourses = 13;
    for (int side = 0; side < 2 && left > 0; ++side) {   // count-ok: left and right
        const int x0 = side ? kAcross - left : 0;
        const auto out = [&](int x) { return side ? (float)(x - x0) : (float)(left - 1 - x); };
        const auto top = [&](int x) { return fmaxf(roof - 0.55f * out(x), 0.0f); };
        for (int k = 0; k < kCourses; ++k)   // the wall, then its courses, which run toward you
            sheet(cv, x0, x0 + left, k ? kGap : kBrick, kGap, [&](int x, float& lo, float& hi) {
                lo = top(x), hi = (float)kBench;
                if (k) hi = floorf(lo + (hi - lo) * (float)k * (1.0f / (float)kCourses) + 0.5f), lo = hi - 1.0f;
                return (uint8_t)0;
            });
        box(cv, side ? (float)x0 : (float)(left - 2), roof, 2.0f, (float)kBench - roof, kGap);
    }
    sheet(cv, 0, kAcross, 0x241826, kGap, [&](int x, float& lo, float& hi) {
        const float out = fmaxf(in - (float)x, (float)(x - kAcross + 1) + in);
        lo = 0.0f;
        hi = fmaxf(roof - (out > 0.0f ? 0.55f * out - 1.0f : 0.0f), 0.0f);   // (a row over the walls' upper edge, or the wall behind shows through)
        return (uint8_t)0;
    });
    for (int k = 0; k < 5; ++k) {   // count-ok: beams
        const float at = in + ((float)k + 0.5f) * ((float)kAcross - 2.0f * in) * 0.2f, lean = (at - 160.0f) * 0.02f, wide = 4.0f + 3.0f * fabsf(lean);
        for (float y = roof; y > 0.0f; y -= 3.0f) box(cv, at + (roof - y) * lean - (lean < 0.0f ? wide - 4.0f : 0.0f), y - 3.0f, wide, 3.0f, kBeam);
    }
    box(cv, in, roof, (float)kAcross - 2.0f * in, 3.0f, kBeam);
    box(cv, in, roof, (float)kAcross - 2.0f * in, 1.0f, kLitBeam);
}

// DRIVE lights the wall round the hearth: the backdrop once more there, two of its colours nearer the fire's or the night's. In steps, so that it is
// sent again only now and then
void glow(Canvas& cv, const Backdrop& still, float drive) {
    constexpr int kSteps = 6, x0 = 35, y0 = 42, wide = 138, high = kBench - y0;
    static Backdrop lit;
    const int step = nearest(drive * (float)kSteps);
    const uint32_t hash = (still.hash ^ (uint32_t)(step + 1)) * 16777619u;
    if (lit.hash != hash) {
        lit = still;
        lit.hash = hash;
        const auto by = [&](uint32_t night, uint32_t fire) { return rgb565(mix(fire, night, nearest(255.0f * (float)step / (float)kSteps))); };
        for (uint16_t& p : lit.pal) {
            if (p == rgb565(kLitBrick)) p = by(0x6c3830, 0xb8643c);
            else if (p == rgb565(kLitStone)) p = by(0x746468, 0xd0a484);
        }
    }
    // round the fire, not behind it
    constexpr int kIn = 33, kArch = 36;
    for (const Figure& f : {Figure{x0, y0, kIn, high}, Figure{x0 + wide - kIn, y0, kIn, high}, Figure{x0 + kIn, y0, wide - 2 * kIn, kArch}})
        cv.picture(f.x * kPx, f.y * kPx, f.w, f.h, lit, f.x, f.y, kPx);
}

void fire(Canvas& cv, const Amp& a, uint32_t runMs, float awake) {
    const float t = (float)(runMs % 1000000u) * 0.001f, tall = (float)kHearthTall * (0.32f + 0.60f * a.drive) * (0.25f + 0.75f * a.wet) * awake;
    static constexpr uint32_t kFlame[] = {0xc83c28, 0xf08430, 0xffd060};
    for (int i = 0; i < 3; ++i) {   // count-ok: the outer flame to the heart
        const float part = 1.0f - 0.29f * (float)i, half = (float)kHearthHalf * 0.86f * (0.55f + 0.45f * part);
        const int x0 = kHearthX - (int)half, x1 = kHearthX + (int)half + 1;
        sheet(cv, x0, x1, kFlame[i], kFlame[i], [&](int x, float& lo, float& hi) {
            const float u = (float)(x - kHearthX) / half;
            float licks = 0.64f * sqrtf(fmaxf(1.0f - u * u, 0.0f));   // the bed; out of it stand tongues, no two alike, that lean, part and meet, each in its own time
            static constexpr struct { float at, tall, slim; } kTongue[] = {{-0.58f, 0.80f, 2.7f}, {-0.14f, 1.04f, 2.0f}, {0.33f, 0.90f, 2.9f}, {0.68f, 0.66f, 3.2f}};
            float own = 0.0f;
            for (const auto& k : kTongue) {
                const float side = (u - k.at - 0.11f * sinf(t * 2.7f + own)) * k.slim;
                licks = fmaxf(licks, k.tall * (1.0f + 0.12f * sinf(t * 4.6f + 1.7f * own)) * (1.0f - powf(fabsf(side), 1.5f)));
                own += 2.1f;
            }
            hi = (float)kBench;   // (behind the iron)
            lo = (float)kHearthFoot - tall * part * licks;
            return (uint8_t)0;
        });
    }
}

// Where she is on the swing `since` ms after a blow at `low`: a moment on the iron, off it fast and slower toward the top, and a good while later the hammer
// goes to her shoulder. A quick next blow finds her wherever she has come to, so on fast hits she taps
float swing(float since, float low) {
    constexpr float kStays = 75.0f, kRises = 460.0f, kWaits = 1700.0f, kShoulders = 420.0f;
    const float left = 1.0f - unit((since - kStays) * (1.0f / kRises)), u = unit((since - kWaits) * (1.0f / kShoulders));
    return kRaised + (low - kRaised) * left * left + (kRests - kRaised) * u * u * (3.0f - 2.0f * u);
}
float swingNow(const Moves& moves, float low) {
    const float since = (float)moves.past[0];
    return since < 30.0f && swing((float)moves.past[1] - since, low) < kFalls - 0.2f ? kFalls : swing(since, low);   // from high up she is seen once on her way down
}

}  // namespace

void forge(Canvas& cv, const Backdrop* still, const Backdrop* cast, uint32_t lane, const Heard& heard, const Amp& to, const Moves& moves) {
    Glide& g = gGlide;
    const float frames = heard.dtMs() * 0.03f, way = heard.opened() ? 1.0f : 1.0f - powf(0.65f, frames), up = heard.opened() ? 1.0f : 1.0f - powf(0.4f, frames);
    const auto go = [](float& v, float where, float part) { v += (where - v) * part; };
    go(g.a.drive, to.drive, way);
    for (int i = 0; i < kTones; ++i) go(g.a.tone[i], to.tone[i], way);
    go(g.a.presence, to.presence, way);
    go(g.a.levelDb, to.levelDb, way);
    go(g.a.cab, to.cab, heard.opened() ? 1.0f : 1.0f - powf(0.82f, frames));
    go(g.a.wet, to.wet, way);

    // the iron: as thick as each pitch is loud, and as the tone knobs make it
    float loud[Heard::kSpan];
    for (int i = 0; i < Heard::kSpan; ++i) {
        const float a = fmaxf(heard.now(2 * i), heard.rest(2 * i)), b = fmaxf(heard.now(2 * i + 1), heard.rest(2 * i + 1));
        loud[i] = unit(((a > b ? a : b) + 60.0f) * (1.0f / 46.0f));
    }
    for (int i = 0; i < Heard::kSpan; ++i) {
        constexpr int kReach = 4;
        float sum = 0.0f;
        for (int k = -kReach; k <= kReach; ++k) sum += (float)(kReach + 1 - abs(k)) * loud[i + k < 0 ? 0 : i + k < Heard::kSpan ? i + k : Heard::kSpan - 1];
        const float hz = spectrum::pitchAt(2.0f * (float)i), low = 1.0f / (1.0f + (hz / 300.0f) * (hz / 300.0f)), high = 1.0f - 1.0f / (1.0f + (hz / 1900.0f) * (hz / 1900.0f));
        const float thick = 9.0f + g.a.levelDb + 34.0f * sum / (float)((kReach + 1) * (kReach + 1)) + 1.7f * (low * g.a.tone[0] + (1.0f - low - high) * g.a.tone[1] + high * g.a.tone[2]);
        go(g.thick[i], 5.0f + 24.0f / (1.0f + expf((18.0f - thick) * (1.0f / 11.0f))), up);   // (flat iron, never a loaf: 5 to 29, and LEVEL is seen on it wherever it stands)
    }
    const auto thickAt = [&](int x) {
        const float at = fmaxf(0.0f, fminf((float)x * ((float)Heard::kSpan / (float)kAcross) - 0.5f, (float)Heard::kSpan - 1.001f));
        const float end = (float)(x - kFrom < kTo - 1 - x ? x - kFrom : kTo - 1 - x) * (1.0f / 8.0f);
        return between(g.thick[(int)at], g.thick[(int)at + 1], at - floorf(at)) * sqrtf(unit(end + 0.1f));
    };

    const bool strikes = moves.past[0] < 1700u;
    go(g.awake, strikes ? 1.0f : 0.62f, strikes ? way : 0.12f * way);
    if (still) glow(cv, *still, g.a.drive * (0.4f + 0.6f * g.a.wet) * g.awake);
    const uint32_t litLane = mix(0xffe8d0, lane, 110);
    const auto stands = [&](const Figure& f, int x, int y) { if (cast) cv.figure(x * kPx, y * kPx, f.w, f.h, *cast, f.x, f.y, lane, litLane); };
    stands(kTiny, 228, 61);   // on the sill, so behind the sides of a large room
    room(cv, g.a.cab);
    fire(cv, g.a, moves.runMs, g.awake);
    // the smith: she strikes on the hits, always at one place, and bends to where the iron is there
    if (moves.past[0] < g.sinceMs || heard.opened()) {
        const int row = nearest((float)kBench - thickAt(kStrike));
        g.blow = row >= (kFace[0] + kFace[1]) / 2;
        g.lean = row - kFace[g.blow];
        g.lean = g.lean > 4 ? 4 : g.lean < -4 ? -4 : g.lean;   // count-ok: art pixels
    }
    g.sinceMs = moves.past[0];
    const float low = kSmith[kBlows + g.blow].at, at = swingNow(moves, low);
    int pose = at >= low - 0.03f ? kBlows + g.blow : 0;
    while (pose < kBlows - 1 && at > 0.5f * (kSmith[pose].at + kSmith[pose + 1].at)) ++pose;
    const float down = unit((at - kRaised) / (low - kRaised)), waits = unit(((float)moves.past[0] - 500.0f) * 0.002f);
    const int bend = nearest((float)g.lean * down), breath = nearest(0.5f - 0.5f * cosf((float)(moves.runMs % 2600u) * (2.0f * kPi / 2600.0f)) * waits);   // all of her goes with the iron's height; waiting, she breathes
    const Figure& f = kSmith[pose].f;
    const int top = kSmith[pose].y + bend + breath;
    stands({f.x, f.y, f.w, (int16_t)(f.h < kBench - top ? f.h : kBench - top)}, kSmith[pose].x, top);   // (the anvil is before her)

    // and what flies from the fire all the time, so PRESENCE answers between the hits too
    const float embers = (2.0f + 12.0f * g.a.presence) * g.a.wet;
    for (int i = 0; (float)i < embers; ++i) {
        const float at = (float)(moves.runMs % 1000000u) * 0.00055f * (1.0f + 0.13f * (float)(i % 5)) + 0.37f * (float)i, u = at - floorf(at);
        const float size = (u < 0.6f ? 2.0f : 1.0f) * unit(embers - (float)i);
        box(cv, (float)kHearthX + (float)(i * 23 % 47 - 23) * (1.0f + 1.6f * u * g.a.presence) + 5.0f * sinf(6.0f * u + (float)i), (float)kHearthFoot - 14.0f - u * (26.0f + 84.0f * g.a.presence), size, size, heat(1.0f - 0.7f * u));
    }

    const float struck = ringing(moves, 60.0f, 220.0f), hot = g.a.wet * (0.24f + 0.62f * g.a.drive);
    // the iron in three flat tones, its side in the shade last; over them its edge, where PRESENCE has the high pitches shine; and where it was struck it is white for a moment
    static constexpr struct { float from, to, hotter, more; } kTone[] = {{0.0f, 0.26f, 1.16f, 0.0f}, {0.26f, 0.62f, 1.0f, 0.0f}, {0.62f, 1.0f, 0.78f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.22f}, {0.0f, 0.0f, 1.0f, 0.2f}};
    constexpr int kEdge = 3, kStruck = 4;
    const int half = nearest((6.0f + 16.0f * struck) * unit(4.0f * struck));
    for (int k = 0; k <= kStruck; ++k) {
        const auto& tone = kTone[k];
        const bool there = k == kStruck;
        sheet(cv, there ? kStrike - half : kFrom, there ? kStrike + half : kTo, heat(hot * tone.hotter + tone.more + (there ? 0.3f * struck : 0.0f)), 0, [&](int x, float& lo, float& hi) {
            const float thick = thickAt(x), top = floorf((float)kBench - thick + 0.5f), u = (float)(x - kStrike) / (float)half;
            lo = top + tone.from * thick;
            hi = there ? top + 1.0f + 5.0f * (1.0f - u * u) : k == kEdge ? top + 1.0f + 9.0f * g.a.presence * g.a.wet * unit((float)(x - 30) * (1.0f / 270.0f)) : tone.to < 1.0f ? top + tone.to * thick : (float)kBench;
            hi = fminf(hi, (float)kBench);
            return (uint8_t)0;
        });
    }

    // PRESENCE: the sparks
    const int sparks = nearest((5.0f + 16.0f * g.a.presence) * g.a.wet * (0.3f + 0.7f * g.a.drive));
    for (int h = 0; h < 4; ++h)   // count-ok: hits whose sparks still fly
        for (int i = 0; i < sparks; ++i) {
            const float age = (float)moves.past[h] * 0.001f, life = 0.35f + 0.45f * (float)(i * 29 % 31) * (1.0f / 31.0f), u = age / life;
            if (u >= 1.0f) continue;
            const float way = -0.35f - 2.45f * (float)((i * 17 + h * 5) % 23) * (1.0f / 23.0f), fast = (40.0f + 190.0f * g.a.presence) * (0.35f + 0.65f * (float)(i * 11 % 19) * (1.0f / 19.0f));
            const float out = 0.32f * fast * (1.0f - expf(-4.0f * age));
            const float size = (u < 0.5f ? 2.0f : 1.0f) + (g.a.presence > 0.5f ? 1.0f : 0.0f), px = (float)kStrike + cosf(way) * out * 2.2f;
            const float py = (float)(kFace[g.blow] + g.lean) - 2.0f + sinf(way) * out * 1.6f + 90.0f * age * age;
            if (px > 0.0f && px < (float)kAcross && py > 0.0f && py < (float)kBench) box(cv, px, py, size, size, heat(1.0f - 0.6f * u));
        }
}

}  // namespace gfx::scenes
