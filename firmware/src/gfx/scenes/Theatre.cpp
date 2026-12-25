#include "gfx/scenes/Theatre.h"

#include <string.h>

#include <initializer_list>

#include "gfx/Spectrum.h"
#include "gfx/fonts/Fonts.h"

namespace gfx {
namespace theatre {
namespace {

using scenes::nearest;
// The curtain as the picture has it (tools/art/paper_theatre.py): cloth, lit, in shade, to be painted over; and what else stands in front of the ridges
constexpr uint32_t kRim = 0xd69654;   // the edge of what stands in the first row
constexpr uint32_t kCloth[3] = {0x5a5a5a, 0x7a7a7a, 0x3a3a3a}, kInFront[3] = {kHem, kRim, kDark};
constexpr int kCloths[3] = {128, 173, 76};   // how much of its lane's colour each tone is, of 255; the rest is night
constexpr int kFlat = 2;   // no higher than this there is no sound: the stage, and no edge to it
constexpr uint32_t kNight = 0x0e0816, kLit = 0xffe082;
constexpr int kShade = 80;   // how much night is in paper that lies in shade, of 255

Backdrop gCurtain;
uint16_t gFront;   // its palette's entries that stand in front, a bit each

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

int rows(int v) { return v * kPx; }

}  // namespace

const Backdrop* inColour(const Backdrop* bd, uint32_t c) {
    if (!bd) return nullptr;
    const uint32_t hash = (bd->hash ^ c) * 16777619u + 1u;
    if (gCurtain.hash == hash) return &gCurtain;
    gCurtain = *bd;
    gCurtain.hash = hash;
    gFront = 0;
    for (int i = 0; i < kBackdropColours; ++i) {
        for (int k = 0; k < 3; ++k) {   // count-ok: the two lists above
            if (bd->pal[i] == rgb565(kCloth[k])) gCurtain.pal[i] = rgb565(mix(c, kNight, kCloths[k])), gFront |= (uint16_t)(1u << i);
            if (bd->pal[i] == rgb565(kInFront[k])) gFront |= (uint16_t)(1u << i);
        }
    }
    return &gCurtain;
}

Stage::Stage(Canvas& cv) : cv_(cv) {
    memset(top_, kEdge, sizeof top_);
    memset(roof_, kBase - kTallest, sizeof roof_);
    if (!gCurtain.px) return;
    const auto infront = [](int x, int y) { return gFront >> (gCurtain.px[y * (kAcross / 2) + x / 2] >> (x & 1) * 4 & 15) & 1; };
    for (int x = 0; x < kAcross; ++x) while (top_[x] > kBase - kTallest && infront(x, top_[x] - 1)) --top_[x];
    for (int i = 0; i < 2 * kSides; ++i) {   // the curtain narrows to its cord: over that it hangs before the ridges again
        const int x = i < kSides ? i : kAcross - 1 - (i - kSides);
        int y = top_[x];
        while (y > kBase - kTallest && !infront(x, y - 1)) --y;
        roof_[i / kSides][i % kSides] = (uint8_t)y;
    }
}

int Stage::peak(int x, int h) const {
    const int side = x < kSides ? x : kAcross - 1 - x, most = side < kSides ? kBase - roof_[x >= kSides][side] : kTallest;
    return h < most ? h : most;
}

void Stage::seen(int x0, int x1, uint32_t c, uint32_t lit) {
    constexpr int kGap = 5;   // columns: hidden for as long as this, it is two parts, which the frame's list holds in less room
    const int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    int from = -1, last = -1;
    for (int x = x0; x <= x1; ++x) {
        const bool here = x < x1 && hi[x] > lo[x];
        if (from >= 0 && (x == x1 || (here && x - last > kGap))) {
            cv_.columns(rows(from), lo + from, hi + from, gColumns.pick + from, last + 1 - from, c, lit, kPx);
            from = -1;
        }
        if (here) { if (from < 0) from = x; last = x; }
    }
}

void Stage::band(const uint8_t* h, int from, int thick, int x0, int x1, uint32_t c, int over) {
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int x = x0; x < x1; ++x) {
        const int high = peak(x, h[x]), y = kBase - high + from, to = high > over ? y + thick : y, end = to < top_[x] ? to : top_[x];
        lo[x] = (int16_t)rows(y);
        hi[x] = (int16_t)rows(end > y ? end : y);
    }
    memset(gColumns.pick, 0, kAcross);
    seen(x0, x1, c, c);
}

// The light of a crest: one art pixel along the flank that faces the sun, unbroken however steep, and none on the other. `y`: its rows
void Stage::rim(const uint8_t* y, const Paper& p) {
    constexpr int kLook = 4, kSun = kAcross / 2, kUnder = 14;   // which way a flank faces, over so many columns; both flanks under the sun itself
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int x = 0; x < kAcross; ++x) {
        const int l = x > kLook ? x - kLook : 0, r = x + kLook < kAcross ? x + kLook : kAcross - 1, falls = y[r] - y[l];   // over 0: down to the right
        const bool turned = x >= p.lit0 && x < p.lit1, sunny = p.rim > 1 || (x < kSun - kUnder ? falls > 0 : x > kSun + kUnder ? falls < 0 : true);
        const int l1 = x ? y[x - 1] : y[x], r1 = x + 1 < kAcross ? y[x + 1] : y[x], next = l1 > r1 ? l1 : r1;
        int end = kBase - y[x] > p.flat && p.rim && (sunny || turned) ? y[x] + (turned ? 2 : 1) : y[x];   // count-ok: art pixels
        if (end > y[x] && sunny && next > end) end = next;
        lo[x] = (int16_t)rows(y[x]);
        hi[x] = (int16_t)rows(end < top_[x] ? end : top_[x] > y[x] ? top_[x] : y[x]);
        gColumns.pick[x] = turned;
    }
    seen(0, kAcross, p.edge, kLit);
}

// Where the shade at a sheet's foot begins: a third of its own outline, taken wide. `y`: its rows
void Stage::feet(const uint8_t* y, uint8_t* at) {
    constexpr int kWide = 9;   // columns to each side
    int sum = 0;
    for (int i = -kWide; i <= kWide; ++i) sum += kBase - y[i < 0 ? 0 : i];
    for (int x = 0; x < kAcross; ++x) {
        at[x] = (uint8_t)(kBase - (sum + 3 * kWide) / (3 * (2 * kWide + 1)));   // count-ok: a third, rounded
        sum += y[x > kWide ? x - kWide : 0] - y[x + kWide + 1 < kAcross ? x + kWide + 1 : kAcross - 1];
    }
}

void Stage::ridge(const uint8_t* h, const Paper& p, int base) {
    constexpr int kCast = 2, kScrap = 4;   // what stands before it throws a shadow so wide on it; a piece of it less than so tall or wide is left out
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t y[kAcross], foot[kAcross], shade[kAcross];
    for (int x = 0; x < kAcross; ++x) y[x] = (uint8_t)(kBase - peak(x, h[x] + kBase - base));
    feet(y, foot);
    int x0 = kAcross, x1 = 0;   // the columns where it is seen: the list holds no others
    for (int x = 0; x < kAcross;) {
        int end = x, tall = 0;
        for (; end < kAcross && y[end] < top_[end]; ++end) tall = top_[end] - y[end] > tall ? top_[end] - y[end] : tall;
        const bool scrap = end - x < kScrap || tall < kScrap, small = tall < 2 * kScrap;
        if (end > x && !scrap) x0 = x < x0 ? x : x0, x1 = end;
        for (; x < end; ++x) {
            int cast = top_[x];
            for (const int i : {x - 1, x + 1}) if (i >= 0 && i < kAcross && top_[i] < cast) cast = top_[i];
            cast = small ? top_[x] : cast - kCast;
            if (scrap) y[x] = top_[x];
            shade[x] = cast < foot[x] ? (uint8_t)(cast > y[x] ? cast : y[x]) : foot[x] > y[x] ? foot[x] : y[x];
        }
        if (x < kAcross) shade[x] = y[x], ++x;
    }
    if (x1 <= x0) return;
    memset(gColumns.pick, 0, kAcross);
    for (int x = x0; x < x1; ++x) {
        lo[x] = (int16_t)rows(y[x]);
        hi[x] = (int16_t)rows(shade[x] < top_[x] ? shade[x] : y[x] < top_[x] ? top_[x] : y[x]);
    }
    seen(x0, x1, p.c, p.c);
    for (int x = x0; x < x1; ++x) {
        lo[x] = (int16_t)rows(shade[x]);
        hi[x] = (int16_t)rows(shade[x] < top_[x] ? top_[x] : shade[x]);
    }
    const uint32_t dark = mix(kNight, p.c, p.calm ? kShade / 2 : kShade);
    seen(x0, x1, dark, dark);
    rim(y, p);
    for (int x = x0; x < x1; ++x) if (y[x] < top_[x]) top_[x] = y[x];
}

void Stage::front(const uint8_t* h, const Paper& p, float heat, int snow) {
    const uint32_t c = p.c;
    band(h, 0, kEdge, 0, kAcross, c);
    {
        int16_t *const lo = gColumns.a, *const hi = gColumns.b;
        uint8_t y[kAcross], foot[kAcross];
        for (int x = 0; x < kAcross; ++x) y[x] = (uint8_t)(kBase - peak(x, h[x]));
        feet(y, foot);
        for (int x = 0; x < kAcross; ++x) {
            const int at = y[x] + 3 > foot[x] ? y[x] + 3 : foot[x];   // count-ok: a low one keeps its own colour on top
            lo[x] = (int16_t)rows(at);
            hi[x] = (int16_t)rows(top_[x] > at ? top_[x] : at);
        }
        const uint32_t dark = mix(kNight, c, kShade);
        seen(0, kAcross, dark, dark);
    }
    int tallest = 0;
    for (int x = 0; x < kAcross; ++x) tallest = h[x] > tallest ? h[x] : tallest;
    if (tallest > snow) {
        int16_t *const lo = gColumns.a, *const hi = gColumns.b;
        for (int x = 0; x < kAcross; ++x) {
            const int deep = h[x] > snow ? (h[x] - snow) * 6 / 10 : 0, y = kBase - peak(x, h[x]), end = y + (deep < 9 ? deep : 9);   // count-ok: how deep it lies
            lo[x] = (int16_t)rows(y);
            hi[x] = (int16_t)rows(end < top_[x] ? end : y);
        }
        seen(0, kAcross, mix(0xfffaee, c, 204), c);
    }
    if (heat > 0.02f) {
        const int n = nearest(1.0f + 5.0f * heat);
        band(h, 0, 2 * n, 0, kAcross, mix(0xce3e2c, c, nearest(255.0f * unit(0.35f + heat))), kFlat);
        band(h, 0, n, 0, kAcross, mix(0xff963c, c, nearest(255.0f * unit(0.5f + heat))), kFlat);
    }
    uint8_t y[kAcross];
    for (int x = 0; x < kAcross; ++x) y[x] = (uint8_t)(kBase - peak(x, h[x]));
    rim(y, p);
    for (int x = 0; x < kAcross; ++x) if (const int y = kBase - peak(x, h[x]); y < top_[x]) top_[x] = (uint8_t)y;
}

void Stage::keep(int k) {
    for (int i = 0; i < kAcross / kStep; ++i) {
        uint8_t& at = near_[k - 1][i] = kEdge;
        for (int x = i * kStep; x < (i + 1) * kStep; ++x) at = top_[x] < at ? top_[x] : at;
    }
}

void Stage::bank(const uint8_t* up, int middle, int k, uint32_t c) {
    constexpr int kCast = 2;
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    memset(gColumns.pick, 0, kAcross);
    for (int pass = 0; pass < 2; ++pass) {   // count-ok: its shadow, the paper
        for (int x = 0; x < kAcross; ++x) {
            const int y = kBase - peak(x, kBase - middle + up[x]), foot = up[x] ? middle + up[x] / 2 + (up[x] == 1) : y, near = near_[k - 1][x / kStep];
            const int from = pass || foot < y ? y : foot, end = up[x] == 0 ? from : pass == 0 ? foot + (up[x] > kCast ? kCast : up[x] - 1) : foot, seen_ = end < near ? end : near;
            lo[x] = (int16_t)rows(from);
            hi[x] = (int16_t)rows(seen_ > from ? seen_ : from);
            if (uint8_t* next = k < kBanks && up[x] ? &near_[k][x / kStep] : nullptr; next && y - kLand < *next) *next = (uint8_t)(y - kLand);
        }
        const uint32_t tone = pass ? c : 0x7c5c80;
        seen(0, kAcross, tone, tone);
    }
}

void under(float* a, int n) {
    constexpr float kSoft = 0.75f * (float)kTallest, kRoom = (float)kTallest - kSoft;
    float most = 0.0f;
    for (int i = 0; i < n; ++i) most = a[i] > most ? a[i] : most;
    if (most <= kSoft) return;
    const float by = (kSoft + kRoom * (1.0f - expf((kSoft - most) / kRoom))) / most;
    for (int i = 0; i < n; ++i) a[i] *= by;
}

int columnOf(float hz, float wide) {
    const float u = log2f(hz / spectrum::kFrom) / log2f(spectrum::kTo / spectrum::kFrom);
    const int x = nearest((float)kAcross * (0.5f + (u - 0.5f) * wide));
    return x < 0 ? 0 : x > kAcross ? kAcross : x;
}

void cut(const float* a, int n, const Stand& s, uint8_t* h) {
    constexpr float kFoot = 2.0f;   // what ends before the curtain slopes down to the stage
    memset(h, 0, kAcross);
    const float each = (float)kAcross / (float)n * s.wide, first = 0.5f * ((float)kAcross - each * (float)(n - 1)) + (float)s.aside;
    const auto line = [&](float x0, float h0, float x1, float h1) {
        if (x1 < x0) { float t = x0; x0 = x1; x1 = t; t = h0; h0 = h1; h1 = t; }
        const int from = x0 <= 0.0f ? 0 : (int)ceilf(x0), to = x1 >= (float)(kAcross - 1) ? kAcross - 1 : (int)floorf(x1);
        const float slope = x1 > x0 ? (h1 - h0) / (x1 - x0) : 0.0f;
        for (int x = from; x <= to; ++x) {
            const int at = nearest(h0 + slope * ((float)x - x0));
            if (at > h[x]) h[x] = (uint8_t)(at < kTallest ? at : kTallest);
        }
    };
    float x = first + s.lean * a[0], y = a[0];
    line(first - y / kFoot, 0.0f, x, y);
    for (int i = 1; i < n; ++i) {
        const float to = first + each * (float)i + s.lean * a[i];
        line(x, y, to, a[i]);
        x = to;
        y = a[i];
    }
    line(x, y, first + each * (float)(n - 1) + y / kFoot, 0.0f);
    constexpr int kSteep = 4;   // no wall: what leans over has a slope under it
    for (int i = 1; i < kAcross; ++i) if (h[i] + kSteep < h[i - 1]) h[i] = (uint8_t)(h[i - 1] - kSteep);
    for (int i = kAcross - 1; i--;) if (h[i] + kSteep < h[i + 1]) h[i] = (uint8_t)(h[i + 1] - kSteep);
}

void sun(Canvas& cv, float up, float warm, uint32_t c) {
    constexpr int kX = 160, kY = 88, kRises = 31, kR = 22;
    const int y = rows(kY - nearest((float)kRises * up)), r = rows(kR) + nearest((float)kPx * 5.0f * up), x = rows(kX);
    const uint32_t face = mix(c, 0xfff0ca, nearest(255.0f * unit(warm)));
    art::disc(cv, x, y, r + rows(6), 0xf6ae80, 255, true);
    art::disc(cv, x, y, r + rows(3), 0xfde2ae, 255, true);
    art::disc(cv, x, y, r, mix(0xfffae6, face, 140), 255, true);
    art::disc(cv, x + rows(2), y + rows(2), r - rows(3), face, 255, true);
}

int barAt(float comp, float top) {
    constexpr float kLetGo = 0.15f;   // under this it goes up
    constexpr int kAway = 18;
    const float u = unit(comp / kLetGo);
    return nearest((float)kAway + ((float)kBase - top - (float)kAway) * u * (2.0f - u));
}

void bar(Canvas& cv, int y, uint32_t c, const uint8_t* h) {
    constexpr int kThick = 2, kFrom = 13, kTo = kAcross - 13, kHemRow = 24;
    const int top = y - kThick;
    if (top <= kHemRow) return;
    for (const int x : {40, kAcross - 41})
        for (int at = 22; at < top; at += 3) cv.fill(rows(x), rows(at), kPx, rows(at + 2 < top ? 2 : top - at), kHem);
    cv.fill(rows(kFrom - 1), rows(top - 1), rows(kTo - kFrom + 2), rows(kThick + 2), 0x140c1a);
    cv.fill(rows(kFrom), rows(top), rows(kTo - kFrom), rows(kThick), mix(kPaper, c, 40));
    cv.fill(rows(kFrom), rows(top), rows(kTo - kFrom), kPx, 0xffecaa);
    if (!h) return;
    const int reach = kBase - y;   // a peak this tall is against it
    for (int x = kFrom; x < kTo; ++x) {
        if (h[x] < reach) continue;
        int end = x;
        while (end < kTo && h[end] >= reach) ++end;
        cv.fill(rows(x - 2), rows(top - 1), rows(end - x + 4), rows(kThick + 2), 0xfffad6);
        x = end;
    }
}

void sparks(Canvas& cv, const uint8_t* h, float heat, uint32_t runMs) {
    if (heat < 0.03f) return;
    constexpr int kFires = 5, kApart = 26;
    int at[kFires], n = 0;
    while (n < kFires) {   // the tallest peaks, apart
        int best = -1;
        for (int x = 18; x < kAcross - 18; ++x) {
            bool close = best >= 0 && h[x] <= h[best];
            for (int i = 0; i < n && !close; ++i) close = x - at[i] < kApart && at[i] - x < kApart;
            if (!close) best = x;
        }
        if (best < 0) break;
        at[n++] = best;
    }
    const float t = (float)(runMs % 100000u) * 0.001f;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i <= (int)(5.0f * heat); ++i) {   // count-ok: up to six from each
            const float q0 = t * (0.9f + 0.1f * (float)i) + (float)i * 0.31f + (float)j * 0.17f, q = q0 - floorf(q0);
            const int x = rows(at[j]) + nearest((float)((i * 37 % 23 - 11) * 6) * q), y = rows(kBase - h[at[j]]) - 6 - nearest(q * (40.0f + 70.0f * heat) - 22.0f * q * q);
            const int s = i % 3 == 0 ? 2 * kPx : kPx;
            cv.fill(x, y, s, s, mix(0xec502c, 0xfff4b4, nearest(255.0f * q)), nearest(255.0f * unit(4.0f * (1.0f - q))));
        }
}

void cats(Canvas& cv, const Moves& moves, float where, float dtMs) {
    struct Cat { float x, y, size; int tail; };
    static constexpr Cat kCats[] = {{82.5f, 146.0f, 1.05f, 1}, {235.5f, 147.0f, 0.9f, -1}};   // where it sits, its foot under the stage's edge
    static struct { float looks[2]; uint32_t last; uint8_t hits; } kept;                        // count-ok: a cat each
    if (moves.past[0] < kept.last) ++kept.hits;
    kept.last = moves.past[0];
    const float turns = 1.0f - powf(0.78f, dtMs * 0.03f);   // by time: the same moment drawn again is the same picture
    constexpr int kWide = 36, kFoot = kEdge + 2;   // it hides the edge it sits on
    for (int i = 0; i < 2; ++i) {   // count-ok: the two
        const Cat& k = kCats[i];
        const float s = k.size, want = fmaxf(-1.0f, fminf(1.0f, (where * (float)kAcross - k.x) * (1.0f / 90.0f)));
        kept.looks[i] += (want - kept.looks[i]) * turns;
        // the tail lies along the edge, and its tip lifts
        const float curls = 0.45f * scenes::swaying(moves.runMs, 2600, (float)i) * scenes::bout((moves.runMs + (uint32_t)i * 4300u) % 8600u, 500, 5700);
        for (const bool rim : {true, false}) {
            float x = k.x + (float)k.tail * 11.0f * s, y = (float)kEdge - 1.5f, way = 0.0f;   // `way`: 0 along the edge, a quarter turn up
            for (int q = 0; q < 17; ++q) {   // count-ok: art pixels of tail
                const float u = (float)q * 0.06f, thick = 3.4f - 1.2f * u;
                if (q > 10) way += 0.17f * (1.0f + 1.6f * curls);
                x += (float)k.tail * cosf(way);
                y -= sinf(way);
                const int more = rim ? kPx : 0, x0 = nearest((x - 0.5f * thick) * kPx) - more, y0 = nearest((y - 0.5f * thick) * kPx) - more, side = nearest(thick * kPx) + 2 * more;
                const int foot = rows(kEdge);
                if (y0 < foot) cv.fill(x0, y0, side, y0 + side < foot ? side : foot - y0, rim ? kRim : kDark);
            }
        }
        // the rest is one outline: shoulders that sit, and over them the head, round, with an ear on each side
        const int ear = kept.hits % 7 == 2 + 3 * i ? (kept.hits & 8 ? 1 : -1) : 0;
        const float flick = ear && moves.past[0] < 220u ? sinf(scenes::kPi * (float)moves.past[0] * (1.0f / 220.0f)) : 0.0f, turned = 2.6f * kept.looks[i];
        int top[kWide + 2];
        for (int c = 0; c < kWide + 2; ++c) {
            const float d = ((float)c - 0.5f - 0.5f * (float)kWide) / s, body = fabsf(d + turned / s), round_ = 1.0f - d * d * (1.0f / 68.9f);
            float y = body < 5.5f ? -13.0f : body < 12.5f ? -13.0f + 0.857f * (body - 5.5f) : -7.0f + 1.75f * (body - 12.5f);
            if (round_ > 0.0f) y = fminf(y, -15.3f - 6.7f * sqrtf(round_));
            for (int q = -1; q <= 1; q += 2) {
                const float f = q == ear ? flick : 0.0f, tip = (float)q * (6.0f + 3.0f * f) + 1.2f * kept.looks[i], tall = -26.0f + 4.0f * f, at = (float)q * 5.0f;
                const float up = d < tip ? (d - (at - 4.0f)) / (tip - at + 4.0f) : ((at + 4.0f) - d) / (at + 4.0f - tip);
                if (up > 0.0f && up <= 1.0f) y = fminf(y, -18.0f + (tall + 18.0f) * up);
            }
            const int row = nearest(k.y + y * s);
            top[c] = row < kEdge ? row : kFoot;
        }
        int16_t *const lo = gColumns.a, *const hi = gColumns.b;
        memset(gColumns.pick, 0, kWide);
        for (const bool rim : {true, false}) {
            for (int c = 1; c <= kWide; ++c) {
                const int side = top[c - 1] < top[c + 1] ? top[c - 1] : top[c + 1], edge = side < top[c] - 1 ? side : top[c] - 1;
                lo[c - 1] = (int16_t)rows(rim ? (edge < kEdge ? edge : kFoot) : top[c]);
                hi[c - 1] = (int16_t)rows(rim ? top[c] : kFoot);
            }
            cv.columns(nearest((k.x - 0.5f * (float)kWide + turned) * kPx), lo, hi, gColumns.pick, kWide, rim ? kRim : kDark, kDark, kPx);
        }
    }
}

void sign(Canvas& cv, const char* whose, const char* what, uint32_t c) {
    constexpr int kTop = 25, kBottom = 37, kGap = 14;
    const Font& f = fonts::kDisplay700_22;
    const int wa = Canvas::measure(f, whose), wb = *what ? Canvas::measure(f, what) + kGap : 0;
    const int half = (wa + wb + 44) / (2 * kPx), x0 = rows(kAcross / 2 - half), w = rows(2 * half), h = rows(kBottom - kTop);
    for (const int x : {x0 + rows(5), x0 + w - rows(6)}) cv.fill(x, rows(19), kPx, rows(kTop - 19), kHem);
    cv.fill(x0 - kPx, rows(kTop) - kPx, w + 2 * kPx, h + 2 * kPx, 0x180c16);
    cv.fill(x0, rows(kTop), w, h, kHem);
    cv.fill(x0 + kPx, rows(kTop) + kPx, w - 2 * kPx, h - 2 * kPx, mix(c, 0x120a16, 56));
    const int left = kWidth / 2 - (wa + wb) / 2;
    cv.text(f, left, rows(kTop) + 3, whose, mix(0xfffae6, c, 90));
    if (*what) cv.text(f, left + wa + kGap, rows(kTop) + 3, what, 0xfff6e0);
}

}  // namespace theatre
}  // namespace gfx
