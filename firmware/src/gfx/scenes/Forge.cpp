#include <string.h>

#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// AMP's place. From the back: the room (its bricks, hearth and window are the backdrop), the fire, the iron on the bench, the hammer, the sparks.
namespace gfx::scenes {
namespace {

constexpr int kAcross = kWidth / kPx, kBench = 130, kTones = 3;               // count-ok: BASS, MID, TREBLE
constexpr int kHearthX = 104, kHearthFoot = 112, kHearthHalf = 37, kHearthTall = 54;   // as tools/art/forge.py has them
constexpr int kFrom = 10, kTo = kAcross - 10;                                 // the iron's ends
constexpr int kHits = 4;                                                      // whose sparks still fly

struct Glide {
    Amp a;
    float thick[Heard::kSpan];
    float x, struckAt[kHits], struckOn[kHits];   // where the hammer is; where it struck, and the iron's row there
    uint32_t sinceMs;
};
Glide gGlide;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float soft(float v) { v = unit(v); return v * v * (3.0f - 2.0f * v); }
void box(Canvas& cv, float x, float y, float w, float h, uint32_t c) { cv.fill(nearest(x * kPx), nearest(y * kPx), nearest(w * kPx), nearest(h * kPx), c); }

// What iron looks like, cold to white hot
uint32_t heat(float q) {
    static constexpr uint32_t kHeat[] = {0x5c6078, 0x8c3c44, 0xd84c2c, 0xf88c34, 0xffd060, 0xfff6d0};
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
    const float in = 48.0f * cab, roof = 2.0f + 28.0f * cab;
    const int left = nearest(in);
    constexpr uint32_t kPlank = 0x64403c, kGap = 0x4c3034, kUnder = 0x442c3c, kBeam = 0x7c5444;
    for (int side = 0; side < 2 && left > 0; ++side) {   // count-ok: left and right
        const int x0 = side ? kAcross - left : 0;
        sheet(cv, x0, x0 + left, kPlank, kGap, [&](int x, float& lo, float& hi) {
            const float out = side ? (float)(x - x0) : (float)(left - 1 - x);
            lo = fmaxf(roof - 0.55f * out, 0.0f);
            hi = (float)kBench;
            return (uint8_t)(((int)out % 13) == 0);
        });
    }
    sheet(cv, 0, kAcross, kUnder, kUnder, [&](int x, float& lo, float& hi) {
        const float out = fmaxf(in - (float)x, (float)(x - kAcross + 1) + in);
        lo = 0.0f;
        hi = fmaxf(roof - (out > 0.0f ? 0.55f * out : 0.0f), 0.0f);
        return (uint8_t)0;
    });
    for (int k = 0; k < 5; ++k) {   // count-ok: beams
        const float at = in + ((float)k + 0.5f) * ((float)kAcross - 2.0f * in) * 0.2f, lean = (at - 160.0f) * 0.02f, wide = 4.0f + 3.0f * fabsf(lean);
        for (float y = roof; y > 0.0f; y -= 3.0f) box(cv, at + (roof - y) * lean - (lean < 0.0f ? wide - 4.0f : 0.0f), y - 3.0f, wide, 3.0f, kBeam);
    }
    box(cv, in, roof, (float)kAcross - 2.0f * in, 3.0f, kBeam);
}

void fire(Canvas& cv, const Amp& a, uint32_t runMs) {
    const float t = (float)(runMs % 1000000u) * 0.001f, tall = (float)kHearthTall * (0.32f + 0.60f * a.drive) * (0.25f + 0.75f * a.wet);
    static constexpr uint32_t kFlame[] = {0xd84c2c, 0xf88c34, 0xffd060};
    for (int i = 0; i < 3; ++i) {   // count-ok: the outer flame to the heart
        const float part = 1.0f - 0.29f * (float)i, half = (float)kHearthHalf * 0.86f * (0.55f + 0.45f * part);
        const int x0 = kHearthX - (int)half, x1 = kHearthX + (int)half + 1;
        sheet(cv, x0, x1, kFlame[i], kFlame[i], [&](int x, float& lo, float& hi) {
            const float u = (float)(x - kHearthX) / half, licks = 1.0f + 0.10f * sinf((float)x * 0.55f + t * 7.0f * part) + 0.08f * sinf((float)x * 0.23f - t * 5.0f);
            hi = (float)kHearthFoot;
            lo = hi - tall * part * licks * powf(fmaxf(1.0f - u * u, 0.0f), 0.6f);
            return (uint8_t)0;
        });
    }
}

}  // namespace

void forge(Canvas& cv, const Heard& heard, const Amp& to, const Moves& moves) {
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
    int most = Heard::kSpan / 2;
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
        go(g.thick[i], thick < 16.0f ? 4.0f + 12.0f * expf((thick - 16.0f) * (1.0f / 12.0f)) : fminf(thick, 64.0f), up);   // (a quiet one gets thinner and thinner, and LEVEL is still seen on it)
        if (i > 9 && i < Heard::kSpan - 10 && g.thick[i] > g.thick[most]) most = i;
    }
    const auto thickAt = [&](int x) {
        const float at = fmaxf(0.0f, fminf((float)x * ((float)Heard::kSpan / (float)kAcross) - 0.5f, (float)Heard::kSpan - 1.001f));
        const float end = (float)(x - kFrom < kTo - 1 - x ? x - kFrom : kTo - 1 - x) * (1.0f / 8.0f);
        return between(g.thick[(int)at], g.thick[(int)at + 1], at - floorf(at)) * sqrtf(unit(end + 0.1f));
    };

    room(cv, g.a.cab);
    fire(cv, g.a, moves.runMs);

    // and what flies from the fire all the time, so PRESENCE answers between the hits too
    const float embers = (2.0f + 12.0f * g.a.presence) * g.a.wet;
    for (int i = 0; (float)i < embers; ++i) {
        const float at = (float)(moves.runMs % 1000000u) * 0.00055f * (1.0f + 0.13f * (float)(i % 5)) + 0.37f * (float)i, u = at - floorf(at);
        const float size = (u < 0.6f ? 2.0f : 1.0f) * unit(embers - (float)i);
        box(cv, (float)kHearthX + (float)(i * 23 % 47 - 23) * (1.0f + 1.6f * u * g.a.presence) + 5.0f * sinf(6.0f * u + (float)i), (float)kHearthFoot - 14.0f - u * (26.0f + 84.0f * g.a.presence), size, size, heat(1.0f - 0.7f * u));
    }

    const float since = (float)moves.past[0], struck = ringing(moves, 60.0f, 220.0f);
    const float hot = g.a.wet * (0.22f + 0.66f * g.a.drive);
    static constexpr float kCuts[][3] = {{0.0f, 1.0f, -0.20f}, {0.10f, 0.86f, -0.09f}, {0.22f, 0.70f, 0.0f}, {0.33f, 0.53f, 0.08f}};   // of its thickness: from, to, and how much hotter
    for (const float* cut : kCuts)
        sheet(cv, kFrom, kTo, heat(hot * (1.0f + 1.4f * cut[2] * (cut[2] > 0.0f ? 1.0f + 2.0f * struck : 1.0f))), 0, [&](int x, float& lo, float& hi) {
            const float thick = thickAt(x), top = floorf((float)kBench - thick + 0.5f);
            lo = top + cut[0] * thick;
            hi = top + cut[1] * thick;
            return (uint8_t)0;
        });
    sheet(cv, kFrom, kTo, heat(hot + 0.16f), 0, [&](int x, float& lo, float& hi) {
        lo = floorf((float)kBench - thickAt(x) + 0.5f);
        hi = lo + 1.0f + 9.0f * g.a.presence * g.a.wet * unit((float)(x - 30) * (1.0f / 270.0f));   // PRESENCE: the high pitches shine
        return (uint8_t)0;
    });
    box(cv, 20.0f, (float)kBench + 1.0f, (float)kAcross - 40.0f, 3.0f, mix(heat(hot), 0x8c94a8, nearest(140.0f * unit(hot))));   // what it throws on the bench

    // the hammer: down on the hits, on the loudest pitch
    if (heard.opened()) g.x = 4.0f * (float)most, g.sinceMs = 1u << 30;
    go(g.x, 4.0f * (float)most, 1.0f - powf(0.86f, frames));
    if (moves.past[0] < g.sinceMs) {
        memmove(g.struckAt + 1, g.struckAt, sizeof g.struckAt - sizeof g.struckAt[0]);
        memmove(g.struckOn + 1, g.struckOn, sizeof g.struckOn - sizeof g.struckOn[0]);
        g.struckAt[0] = g.x;
        g.struckOn[0] = (float)kBench - thickAt(nearest(g.x));
    }
    g.sinceMs = moves.past[0];
    const float raised = soft(since * (1.0f / 170.0f)), y = (float)kBench - thickAt(nearest(g.x)) - 13.0f - 20.0f * raised;
    // its beam: from the head to where it swings, outside at the right
    constexpr float kPivotX = 324.0f, kPivotY = 74.0f;
    const int from = nearest(g.x) + 2;
    const float slope = (kPivotY - y - 6.0f) / (kPivotX - g.x);
    const auto beam = [&](float down, float thick, uint32_t c, uint32_t iron) {
        sheet(cv, from, kAcross, c, iron, [&](int x, float& lo, float& hi) {
            lo = floorf(y + 3.0f + ((float)x - g.x) * slope + down + 0.5f);
            hi = lo + thick;
            const int along = x - from;
            return (uint8_t)((along > 17 && along < 23) || (along > 71 && along < 77));
        });
    };
    beam(0.0f, 6.0f, 0x8c5c40, 0x646c84);
    beam(0.0f, 2.0f, 0xb87c50, 0x9ca4b8);
    box(cv, g.x - 9.0f, y, 18.0f, 12.0f, 0x9ca4b8);
    box(cv, g.x - 9.0f, y, 18.0f, 2.0f, 0xdce0ec);
    box(cv, g.x - 9.0f, y + 10.0f, 18.0f, 2.0f, 0x646c84);

    // PRESENCE: the sparks
    const int sparks = nearest((5.0f + 16.0f * g.a.presence) * g.a.wet * (0.3f + 0.7f * g.a.drive));
    for (int h = 0; h < kHits; ++h)
        for (int i = 0; i < sparks; ++i) {
            const float age = (float)moves.past[h] * 0.001f, life = 0.35f + 0.45f * (float)(i * 29 % 31) * (1.0f / 31.0f), u = age / life;
            if (u >= 1.0f) continue;
            const float way = -0.35f - 2.45f * (float)((i * 17 + h * 5) % 23) * (1.0f / 23.0f), fast = (40.0f + 190.0f * g.a.presence) * (0.35f + 0.65f * (float)(i * 11 % 19) * (1.0f / 19.0f));
            const float out = 0.32f * fast * (1.0f - expf(-4.0f * age));
            const float size = (u < 0.5f ? 2.0f : 1.0f) + (g.a.presence > 0.5f ? 1.0f : 0.0f), px = g.struckAt[h] + cosf(way) * out * 2.2f;
            const float py = g.struckOn[h] - 2.0f + sinf(way) * out * 1.6f + 90.0f * age * age;
            if (px > 0.0f && px < (float)kAcross && py > 0.0f && py < (float)kBench) box(cv, px, py, size, size, heat(1.0f - 0.6f * u));
        }
}

}  // namespace gfx::scenes
