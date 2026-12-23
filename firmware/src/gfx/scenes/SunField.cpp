#include <string.h>

#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// PUMP's place. Sky, field and curtain are the backdrop; the sun, the stems, the leaves and the shadows are drawn here; the faces and Milo
// come off the cast. All is lit from the right, where the sun is.
namespace gfx::scenes {
namespace {

constexpr int kBigFaces = 17, kFacesRow = 6, kSmallFaces = 12, kBig = 50, kSmall = 26;   // the cast's sheet (tools/art/sun_field.py), from upright to down
constexpr float kBigTurn = 2.3f, kSmallTurn = 1.95f;                                    // how far the last of each has bowed, in radians
constexpr float kSunX = 236.0f, kSunY = 66.0f, kBigX = 138.0f;
constexpr int kLeft = 15, kRight = 305;                                                 // between the curtain's sides
constexpr float kFeet = 126.0f, kPageFrom = 147.0f;                                     // the front row's; under this the page has its line
constexpr uint32_t kStem = 0x3c6438, kLitStem = 0x90a850, kEdge = 0x1c2c24, kShadow = 0x3c5434;   // (the shadow is the painter's LOW: the grass in the shade)
constexpr uint32_t kBreezeMs = 5200;
constexpr int kTufts = 17;
constexpr Figure kMilo[] = {{262, 102, 26, 31}, {288, 102, 26, 31}};   // his tail down, and up

struct Glide {
    float length = 0.0f, follow = 0.0f, loud = 0.0f, turned = 0.0f;   // `turned`: how far the sun has gone from the last lane's colour to this one's
    float dips[4] = {};                   // count-ok: the dip now and in the three pictures before: it runs over the field, away from the sun
    float lane[cap::kLanes] = {}, up[cap::kLanes] = {}, bow[cap::kLanes] = {}, speed[cap::kLanes] = {};
    uint32_t c = 0, was = 0;
};
Glide gGlide;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
void box(Canvas& cv, float x, float y, float w, float h, uint32_t c) { cv.fill(nearest(x * kPx), nearest(y * kPx), nearest(w * kPx), nearest(h * kPx), c); }

// A ring, `r` art pixels to its outer edge
void ring(Canvas& cv, float x, float y, float r, float thick, uint32_t c) {
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    const int half = (int)ceilf(r);
    memset(gColumns.pick, 0, (size_t)(2 * half));
    for (int side = -1; side <= 1; side += 2) {
        for (int i = 0; i < 2 * half; ++i) {
            const float d = (float)(i - half) + 0.5f, in = r - thick, far_ = r * r > d * d ? sqrtf(r * r - d * d) : 0.0f, near_ = in * in > d * d ? sqrtf(in * in - d * d) : 0.0f;
            lo[i] = (int16_t)nearest((side < 0 ? y - far_ : y + near_) * kPx);
            hi[i] = (int16_t)nearest((side < 0 ? y - near_ : y + far_) * kPx);
        }
        cv.columns(nearest((x - (float)half) * kPx), lo, hi, gColumns.pick, 2 * half, c, c, kPx);
    }
}

struct Tip { float x, y; };
// A stem of `n` art pixels from (x, y), bent by `turn` radians to the left at its end, more and more on its way up. As few boxes as show it, and none if it is `w` = 0 wide.
Tip stem(Canvas& cv, float x, float y, int n, float turn, float w, bool lit) {
    Tip t = {x, y};
    const float each = 1.0f / (float)n;
    for (int pass = lit ? 0 : 1; pass < 2; ++pass) {   // count-ok: its dark edge, then itself, so no piece's edge lies on the piece before
        t = {x, y};
        float fromX = x, fromY = y;
        for (int i = 0; i < n; ++i) {
            const float u = (float)i * each, a = turn * u * (0.4f * u + 0.6f * sqrtf(u) * u);
            t.x -= sinf(a);
            t.y -= cosf(a);
            const float dx = fabsf(t.x - fromX), dy = fabsf(t.y - fromY);
            if (((dx < 1.0f || dy < 1.0f) && dx + dy < 5.0f && i < n - 1) || w <= 0.0f) continue;
            const bool lies = dx > dy;   // where it lies over it is as thick as where it stands
            const float x0 = fminf(t.x, fromX) - 0.5f * w, y0 = fminf(t.y, fromY) - (lies ? 0.5f * w - 0.5f : 0.0f), wide = dx + w, high = dy + (lies ? w : 1.0f);
            if (!pass) box(cv, x0 - 1.0f, y0 - (lies ? 1.0f : 0.0f), wide + 2.0f, high + (lies ? 2.0f : 0.0f), kEdge);
            else {
                box(cv, x0, y0, wide, high, kStem);
                if (lies) box(cv, x0, y0, wide, 1.0f, kLitStem);
                else if (lit || i > n / 2) box(cv, x0 + wide - 1.0f, y0, 1.0f, high, kLitStem);
            }
            fromX = t.x, fromY = t.y;
        }
    }
    return t;
}
// `side`: -1 to the left, 1 to the right
void leaf(Canvas& cv, float x, float y, int n, int side, float droop) {
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int i = 0; i < n; ++i) {
        const float v = ((float)i + 0.5f) / (float)n, half = 0.5f + 0.17f * (float)n * sinf(kPi * v), mid = y + (float)n * (droop * v * v - 0.16f * sinf(3.0f * v));
        const int at = side > 0 ? i : n - 1 - i;
        lo[at] = (int16_t)nearest((mid - half) * kPx);
        hi[at] = (int16_t)nearest((mid + half) * kPx);
        gColumns.pick[at] = 0;
    }
    const int x0 = nearest(x * kPx) - (side > 0 ? 0 : n * kPx);
    cv.columns(x0, lo, hi, gColumns.pick, n, side > 0 ? kLitStem : kStem, kStem, kPx);
    for (int i = 0; i < n; ++i) lo[i] = (int16_t)(lo[i] + (hi[i] - lo[i]) * 5 / 9);   // its under side
    cv.columns(x0, lo, hi, gColumns.pick, n, side > 0 ? kStem : kEdge, kStem, kPx);
}
void face(Canvas& cv, const Backdrop& cast, const Tip& t, float turn, bool big, uint32_t c) {
    const int count = big ? kBigFaces : kSmallFaces, w = big ? kBig : kSmall, i = nearest(turn * (float)(count - 1) / (big ? kBigTurn : kSmallTurn));
    const int at = i < 0 ? 0 : i < count ? i : count - 1;
    const float on = big ? 4.75f : 2.5f, half = 0.5f * (float)w;   // the face sits a little over the stem's end
    cv.figure(nearest((t.x - on * sinf(turn) - half) * kPx), nearest((t.y - on * cosf(turn) - half) * kPx), w, w, cast, big ? 6 + at % kFacesRow * kBig : 4 + at * kSmall,
              big ? at / kFacesRow * kBig : 3 * kBig, c, mix(0xffecc0, c, 120), 0);   // count-ok: the big ones' rows
}

}  // namespace

void sunField(Canvas& cv, const Backdrop* cast, const Pump& to, const Moves& moves, float dtMs, bool opened) {
    Glide& g = gGlide;
    const float frames = dtMs * 0.03f;
    const auto part = [&](float left) { return opened ? 1.0f : 1.0f - powf(left, frames); };
    const auto go = [](float& v, float where, float way) { v += (where - v) * way; };
    const float way = part(0.6f);
    const uint32_t sunny = to.by >= 0 ? to.colours[to.by] : 0xf8e0b0;
    if (opened) g = Glide(), g.c = g.was = sunny;
    if (g.c != sunny) g.was = mix(g.c, g.was, nearest(255.0f * g.turned)), g.c = sunny, g.turned = 0.0f;
    go(g.turned, 1.0f, part(0.8f));
    go(g.length, unit(log2f(fmaxf(to.lengthMs, 20.0f) * 0.05f) * (1.0f / 5.7f)), way);   // 20 ms to 1 s
    go(g.follow, to.follow, way);
    const float loud = unit((to.pushDb + 42.0f) * (1.0f / 36.0f));
    go(g.loud, loud, part(loud > g.loud ? 0.15f : 0.80f));
    for (int i = 3; i > 0; --i) g.dips[i] = g.dips[i - 1];   // count-ok: Glide::dips
    go(g.dips[0], to.dip, part(to.dip > g.dips[0] ? 0.10f : 0.35f));

    // the sun: the lane that pushes, in its colour. Its rays shoot out with it, and FOLLOW is the rings round it: how much the flowers mind its loudness
    const uint32_t c = mix(g.c, g.was, nearest(255.0f * g.turned));
    const float r = 16.0f + 2.5f * g.loud, glow = 22.0f * g.follow * (0.55f + 0.45f * g.loud);
    const int cx = nearest(kSunX * kPx), cy = nearest(kSunY * kPx);
    for (int i = 1; i <= 3 && glow > 0.2f; ++i) ring(cv, kSunX, kSunY, r + 2.0f + glow * 0.4f * (float)i, fminf(1.0f + 0.05f * glow, 2.0f), mix(0xffe0a0, c, 150 - 30 * i));   // count-ok: three, thin
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int i = 0; i < 12; ++i) {   // count-ok: rays
        const float a = (float)i * (kPi / 6.0f), s = sinf(a), k = cosf(a), tip = r + 3.0f + 8.0f * g.loud, foot = r - 1.0f, wide = 0.17f * r;   // short wedges on its rim, longer with a kick
        const float px[3] = {tip * s, foot * s + wide * k, foot * s - wide * k}, py[3] = {-tip * k, -foot * k + wide * s, -foot * k - wide * s};   // count-ok: a triangle
        const int x0 = nearest(fminf(px[0], fminf(px[1], px[2]))), x1 = nearest(fmaxf(px[0], fmaxf(px[1], px[2]))) + 1;
        for (int x = x0; x < x1; ++x) {
            float up = 999.0f, down = -999.0f;
            for (int e = 0; e < 3; ++e) {   // count-ok: a triangle's sides
                const int f = (e + 1) % 3;
                const float at = fminf(fmaxf((float)x, fminf(px[e], px[f])), fmaxf(px[e], px[f])), run = px[f] - px[e];
                if (fabsf(at - (float)x) > 0.5f) continue;
                const float y = fabsf(run) < 0.01f ? py[e] : py[e] + (py[f] - py[e]) * (at - px[e]) / run;
                up = fminf(up, fabsf(run) < 0.01f ? fminf(py[e], py[f]) : y);
                down = fmaxf(down, fabsf(run) < 0.01f ? fmaxf(py[e], py[f]) : y);
            }
            const bool any = down > up;
            lo[x - x0] = (int16_t)(any ? cy + nearest(up * kPx) : cy);
            hi[x - x0] = (int16_t)(any ? cy + nearest(down * kPx) : cy);
            gColumns.pick[x - x0] = 0;
        }
        cv.columns(cx + x0 * kPx, lo, hi, gColumns.pick, x1 - x0, c, c, kPx);
    }
    // its body: a rim, a tone, and the paler one of the side that is higher
    round(cv, cx, cy, r * kPx, r * kPx, c);
    round(cv, cx, cy, (r - 1.5f) * kPx, (r - 1.5f) * kPx, mix(0xfff0c4, c, 110));
    round(cv, cx + nearest(0.14f * r * kPx), cy - nearest(0.14f * r * kPx), 0.74f * r * kPx, 0.74f * r * kPx, mix(0xfff0c4, c, 190));

    // the field: each lane bows as deep as it is set, and swings up again. The one that is shown stands in front
    cv.pushClip(kLeft * kPx, 0, (kRight - kLeft) * kPx, kHeight);
    const auto spring = [&](int l, float want) {
        const int steps = nearest(dtMs * 0.125f);
        for (int i = 0; i < (steps < 8 ? steps : 8); ++i) {   // count-ok: of 8 ms; a picture that took longer is not caught up with
            g.speed[l] += (want - g.bow[l]) * 0.15f - g.speed[l] * 0.41f;
            g.bow[l] += g.speed[l];
        }
        if (fabsf(want - g.bow[l]) + fabsf(g.speed[l]) < 0.0004f) g.bow[l] = want, g.speed[l] = 0.0f;
        return g.bow[l];
    };
    const auto place = [](int l) { return l < 4 ? 31.0f + 21.3f * (float)l : 170.0f + 21.3f * (float)(l - 4); };   // count-ok: room for the big one
    const auto footOf = [](int l) { return kFeet + (l & 1 ? 0.0f : 4.0f); };
    for (int l = 0; l < cap::kLanes; ++l) {
        go(g.lane[l], l == to.by ? 0.0f : to.lane[l], way);
        go(g.up[l], l == to.by || l == to.shown ? 0.0f : 1.0f, part(0.75f));
        if (g.up[l] < 0.02f) continue;
        // LENGTH is how long the shadows are
        const float x = place(l), foot = footOf(l), head = 1.5f + 2.0f * g.length, down = (3.0f + (kPageFrom - 6.0f - foot - 3.0f) * g.length) * g.up[l];
        const float across = (x < kSunX ? -1.0f : 1.0f) * (3.0f + 33.0f * g.length) * unit(0.3f + fabsf(x - kSunX) * 0.007f) * g.up[l], each = across / down;
        for (float y = 0.0f; y < down; y += 1.0f) box(cv, x + each * y - (each < 0.0f ? 1.5f - each : 1.5f), foot + y, 3.0f + fabsf(each), 1.0f, kShadow);
        round(cv, nearest((x + across) * kPx), nearest((foot + down) * kPx), (5.0f + 3.0f * g.length) * g.up[l] * kPx, head * g.up[l] * kPx, kShadow);
    }
    // a slow breeze goes over the field for as long as it plays: tufts and flowers lean with it one after the other
    const float wind = (float)(moves.runMs % kBreezeMs) * (2.0f * kPi / (float)kBreezeMs);
    const auto breeze = [&](float x) { return sinf(wind - 0.025f * x); };
    for (int i = 0; i < kTufts; ++i) {
        const float x = 24.0f + 16.5f * (float)i + (float)(i * 7 % 5), foot = 137.0f + (float)(i * 5 % 4) * 3.0f, lean = 2.0f * breeze(x);
        for (int k = -1; k <= 1; ++k) {   // count-ok: three blades
            box(cv, x + 2.0f * (float)k, foot - 3.0f, 1.0f, 3.0f, kStem);
            box(cv, (float)nearest(x + 2.5f * (float)k + lean), foot - 6.0f + fabsf((float)k), 1.0f, 3.0f - fabsf((float)k), k ? kStem : kLitStem);
        }
    }
    const float amount = to.shown >= 0 ? g.lane[to.shown] : 0.0f, bow = to.shown >= 0 ? spring(to.shown, g.dips[0] * amount) : 0.0f;
    const float bent = 0.08f + 0.34f * amount + 2.25f * bow + 0.02f * sinf((float)(moves.runMs % 1000000u) * 0.0013f);
    if (to.shown >= 0) {   // the big one's shadow goes with its head, and spreads as that comes down
        const Tip t = stem(cv, kBigX, 181.0f, 98, bent, 0.0f, false);
        const float x = t.x - 10.0f - 10.0f * g.length, y = 138.0f, run = kBigX - x, low = kPageFrom + 1.0f;
        for (float d = 0.0f; d < low - y; d += 1.0f) box(cv, x + run * d / (low - y) - 1.0f, y + d, 3.0f + run / (low - y), 1.0f, kShadow);
        round(cv, nearest(x * kPx), nearest(y * kPx), (15.0f + 4.0f * unit(bow)) * kPx, 4.0f * kPx, kShadow);
    }
    for (int l = 0; l < cap::kLanes && cast; ++l) {
        if (l == to.shown || g.up[l] < 0.02f) continue;
        const float x = place(l), foot = footOf(l), late = unit((kSunX - x) * (1.0f / 210.0f)) * 2.9f;
        const int k = (int)late;
        const float dip = between(g.dips[k], g.dips[k + 1], late - (float)k), b = spring(l, dip * g.lane[l]), turn = 0.10f + 0.25f * g.lane[l] + 1.2f * b;
        const int tall = (l & 1 ? 36 : 30) + l % 3;   // a tall one and a short one in turn
        const float under = (1.0f - g.up[l]) * (float)(tall + 14);
        const bool sinks = under > 0.3f;
        if (sinks) cv.pushClip(0, 0, kWidth, nearest(foot * kPx));
        const Tip t = stem(cv, x, foot + under, tall, turn + 0.05f * breeze(x), 1.6f, false);
        leaf(cv, x, foot + under - 9.0f, 8, l & 1 ? 1 : -1, 0.4f);
        face(cv, *cast, t, turn, false, to.colours[l]);
        if (sinks) cv.popClip();
    }
    if (cast) {
        const Figure& m = kMilo[ringing(moves, 60.0f, 200.0f, 330.0f) > 0.4f];   // his tail minds the hits, a little later than the flowers
        cv.figure(262 * kPx, 117 * kPx, m.w, m.h, *cast, m.x, m.y, 0, 0);
    }
    if (to.shown >= 0 && cast) {
        const Tip t = stem(cv, kBigX, 181.0f, 98, bent, 3.0f, true);
        leaf(cv, kBigX - 2.0f, 137.0f, 18, -1, 0.35f);   // (low, where the stem hardly moves)
        leaf(cv, kBigX, 142.0f, 18, 1, 0.35f);
        face(cv, *cast, t, bent, true, to.colours[to.shown]);
    }
    cv.popClip();
}

}  // namespace gfx::scenes
