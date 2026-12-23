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
constexpr int kStrike = 130;                                                  // where on the iron the hammer lands
constexpr int kPoses = 6, kLow = kPoses - 1, kFalls = 3, kRestsAt = 2;        // the smith, from raised (0) to the blow
constexpr struct { Figure f; int x, y; } kSmith[kPoses] = {{{4, 4, 30, 88}, 169, 41}, {{38, 4, 43, 82}, 155, 47}, {{85, 4, 62, 71}, 134, 58}, {{151, 4, 67, 60}, 128, 69}, {{222, 4, 71, 58}, 125, 71}, {{4, 96, 73, 57}, 123, 72}};
constexpr Figure kTiny = {286, 153, 27, 20};
constexpr int kFace[2] = {109, 119};                                          // the row its hammer's face comes to in the last two
constexpr uint32_t kLitBrick = 0x945038, kLitStone = 0x9c8a84;                // what the fire lights: as the painter has them

struct Glide {
    Amp a;
    float thick[Heard::kSpan];
    int low, lean;       // the pose this blow lands in, and how far he bends for it
    uint32_t sinceMs;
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

// Rows [lo, hi) of columns [x0, x1), from `edge` (a column's two rows)
template <class Edge>
void sheet(Canvas& cv, int x0, int x1, uint32_t c, uint32_t seam, Edge edge) {
    for (int x = x0; x < x1; ++x) {
        float lo, hi;
        gColumns.pick[x - x0] = edge(x, lo, hi);
        const int a = nearest(lo) * kPx, b = nearest(hi) * kPx;
        gColumns.a[x - x0] = (int16_t)a;
        gColumns.b[x - x0] = (int16_t)(b > a ? b : a);
    }
    cv.columns(x0 * kPx, gColumns.a, gColumns.b, gColumns.pick, x1 - x0, c, seam, kPx);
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
        sheet(cv, x0, x0 + left, kBrick, kBrick, [&](int x, float& lo, float& hi) { lo = top(x), hi = (float)kBench; return (uint8_t)0; });
        for (int k = 1; k < kCourses; ++k)   // its courses run toward you
            sheet(cv, x0, x0 + left, kGap, kGap, [&](int x, float& lo, float& hi) {
                hi = floorf(top(x) + ((float)kBench - top(x)) * (float)k * (1.0f / (float)kCourses) + 0.5f);
                lo = hi - 1.0f;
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

void fire(Canvas& cv, const Amp& a, uint32_t runMs) {
    const float t = (float)(runMs % 1000000u) * 0.001f, tall = (float)kHearthTall * (0.32f + 0.60f * a.drive) * (0.25f + 0.75f * a.wet);
    static constexpr uint32_t kFlame[] = {0xc83c28, 0xf08430, 0xffd060};
    for (int i = 0; i < 3; ++i) {   // count-ok: the outer flame to the heart
        const float part = 1.0f - 0.29f * (float)i, half = (float)kHearthHalf * 0.86f * (0.55f + 0.45f * part);
        const int x0 = kHearthX - (int)half, x1 = kHearthX + (int)half + 1;
        sheet(cv, x0, x1, kFlame[i], kFlame[i], [&](int x, float& lo, float& hi) {
            const float u = (float)(x - kHearthX) / half, licks = 1.0f + 0.10f * sinf((float)x * 0.55f + t * 7.0f * part) + 0.08f * sinf((float)x * 0.23f - t * 5.0f);
            hi = (float)kBench;   // (behind the iron)
            lo = (float)kHearthFoot - tall * part * licks * powf(fmaxf(1.0f - u * u, 0.0f), 0.6f);
            return (uint8_t)0;
        });
    }
}

// His pose `since` ms after a hit: down, a moment on the iron, and up again a pose a picture. Long after, he rests half way.
int poseAt(float since, int low) {
    constexpr float kPicture = 33.4f, kStays = 2.0f * kPicture, kWaits = 1500.0f;
    if (since < kStays) return low;
    if (since > kWaits) return since > kWaits + kPicture ? kRestsAt : 1;
    const int up = low - 1 - (int)((since - kStays) * (1.0f / kPicture));
    return up > 0 ? up : 0;
}
// ... and now: from the top he comes down by way of one pose. On quick hits he doesn't swing all the way: he taps, until they stop
int poseNow(const Moves& moves, int low) {
    constexpr float kQuick = 170.0f;
    const float since = (float)moves.past[0], apart = (float)moves.past[1] - since;
    if (apart < kQuick) return since < kQuick ? (poseAt(since, low) > kFalls ? poseAt(since, low) : kFalls) : poseAt(since - kQuick + 67.0f + 33.4f * (float)(low - kFalls), low);
    return since < 30.0f && poseAt(apart, low) < 2 ? kFalls : poseAt(since, low);   // count-ok: the pose between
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

    if (still) glow(cv, *still, g.a.drive * (0.4f + 0.6f * g.a.wet));
    const uint32_t litLane = mix(0xffe8d0, lane, 110);
    const auto stands = [&](const Figure& f, int x, int y) { if (cast) cv.figure(x * kPx, y * kPx, f.w, f.h, *cast, f.x, f.y, lane, litLane); };
    stands(kTiny, 228, 61);   // on the sill, so behind the sides of a large room
    room(cv, g.a.cab);
    fire(cv, g.a, moves.runMs);
    // the smith: he strikes on the hits, always at one place, and bends to where the iron is there
    if (moves.past[0] < g.sinceMs || heard.opened()) {
        const int row = nearest((float)kBench - thickAt(kStrike));
        g.low = row < (kFace[0] + kFace[1]) / 2 ? kLow - 1 : kLow;
        g.lean = row - kFace[g.low - (kLow - 1)];
        g.lean = g.lean > 4 ? 4 : g.lean < -4 ? -4 : g.lean;   // count-ok: art pixels
    }
    g.sinceMs = moves.past[0];
    const int pose = poseNow(moves, g.low), bend = pose >= g.low ? g.lean : pose == g.low - 1 ? g.lean / 2 : 0;   // all of him goes with the iron's height
    const int breath = pose == 0 && moves.runMs % 1100u > 550u;   // while he holds it up he sinks a little and comes back
    stands(kSmith[pose].f, kSmith[pose].x, kSmith[pose].y + bend + breath);

    // and what flies from the fire all the time, so PRESENCE answers between the hits too
    const float embers = (2.0f + 12.0f * g.a.presence) * g.a.wet;
    for (int i = 0; (float)i < embers; ++i) {
        const float at = (float)(moves.runMs % 1000000u) * 0.00055f * (1.0f + 0.13f * (float)(i % 5)) + 0.37f * (float)i, u = at - floorf(at);
        const float size = (u < 0.6f ? 2.0f : 1.0f) * unit(embers - (float)i);
        box(cv, (float)kHearthX + (float)(i * 23 % 47 - 23) * (1.0f + 1.6f * u * g.a.presence) + 5.0f * sinf(6.0f * u + (float)i), (float)kHearthFoot - 14.0f - u * (26.0f + 84.0f * g.a.presence), size, size, heat(1.0f - 0.7f * u));
    }

    const float struck = ringing(moves, 60.0f, 220.0f), hot = g.a.wet * (0.24f + 0.62f * g.a.drive);
    static constexpr struct { float from, to, hotter; } kTone[] = {{0.0f, 0.26f, 1.16f}, {0.26f, 0.62f, 1.0f}, {0.62f, 1.0f, 0.78f}};   // the iron in three flat tones, its side in the shade last
    for (const auto& tone : kTone)
        sheet(cv, kFrom, kTo, heat(hot * tone.hotter), 0, [&](int x, float& lo, float& hi) {
            const float thick = thickAt(x);
            const float top = floorf((float)kBench - thick + 0.5f);
            lo = top + tone.from * thick;
            hi = tone.to < 1.0f ? top + tone.to * thick : (float)kBench;
            return (uint8_t)0;
        });
    sheet(cv, kFrom, kTo, heat(hot + 0.22f), 0, [&](int x, float& lo, float& hi) {
        lo = floorf((float)kBench - thickAt(x) + 0.5f);
        hi = fminf(lo + 1.0f + 9.0f * g.a.presence * g.a.wet * unit((float)(x - 30) * (1.0f / 270.0f)), (float)kBench);   // PRESENCE: the high pitches shine
        return (uint8_t)0;
    });
    const int half = nearest((6.0f + 16.0f * struck) * unit(4.0f * struck));   // where it was struck it is white for a moment
    if (half > 0)
        sheet(cv, kStrike - half, kStrike + half, heat(hot + 0.2f + 0.3f * struck), 0, [&](int x, float& lo, float& hi) {
            const float u = (float)(x - kStrike) / (float)half;
            lo = floorf((float)kBench - thickAt(x) + 0.5f);
            hi = lo + 1.0f + 5.0f * (1.0f - u * u);
            return (uint8_t)0;
        });

    // PRESENCE: the sparks
    const int sparks = nearest((5.0f + 16.0f * g.a.presence) * g.a.wet * (0.3f + 0.7f * g.a.drive));
    for (int h = 0; h < 4; ++h)   // count-ok: hits whose sparks still fly
        for (int i = 0; i < sparks; ++i) {
            const float age = (float)moves.past[h] * 0.001f, life = 0.35f + 0.45f * (float)(i * 29 % 31) * (1.0f / 31.0f), u = age / life;
            if (u >= 1.0f) continue;
            const float way = -0.35f - 2.45f * (float)((i * 17 + h * 5) % 23) * (1.0f / 23.0f), fast = (40.0f + 190.0f * g.a.presence) * (0.35f + 0.65f * (float)(i * 11 % 19) * (1.0f / 19.0f));
            const float out = 0.32f * fast * (1.0f - expf(-4.0f * age));
            const float size = (u < 0.5f ? 2.0f : 1.0f) + (g.a.presence > 0.5f ? 1.0f : 0.0f), px = (float)kStrike + cosf(way) * out * 2.2f;
            const float py = (float)(kFace[g.low - (kLow - 1)] + g.lean) - 2.0f + sinf(way) * out * 1.6f + 90.0f * age * age;
            if (px > 0.0f && px < (float)kAcross && py > 0.0f && py < (float)kBench) box(cv, px, py, size, size, heat(1.0f - 0.6f * u));
        }
}

}  // namespace gfx::scenes
