#include "gfx/scenes/Theatre.h"

#include <string.h>

#include <initializer_list>

#include "gfx/Spectrum.h"
#include "gfx/fonts/Fonts.h"

namespace gfx {
namespace theatre {
namespace {

using scenes::nearest;
// As tools/art/paper_theatre.py paints them: the cloth's three tones, to be painted over, and what else stands before
// the ridges
constexpr uint32_t kRim = 0xd69654;
constexpr uint32_t kCloth[3] = {0x5a5a5a, 0x7a7a7a, 0x3a3a3a}, kInFront[3] = {kHem, kRim, kDark};
constexpr int kCloths[3] = {128, 173, 76};   // how much of its lane's colour each tone is, of 255
constexpr int kFlat = 2;   // no sound up to here: the stage, with no edge
constexpr uint32_t kNight = 0x0e0816, kLit = 0xffe082;
constexpr int kShade = 80;   // how much night is in shaded paper, of 255

Backdrop gCurtain;
uint16_t gFront;   // its palette's entries that stand in front, a bit each

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

constexpr int rows(int v) { return v * kPx; }
constexpr int kGround = rows(kBase);

}   // namespace

const Backdrop* inColour(const Backdrop* bd, uint32_t c) {
    if (!bd) return nullptr;
    const uint32_t hash = (bd->hash ^ c) * 16777619u + 1u;
    if (gCurtain.hash == hash) return &gCurtain;
    gCurtain = *bd;
    gCurtain.hash = hash;
    gFront = 0;
    for (int i = 0; i < kBackdropColours; ++i) {
        for (int k = 0; k < 3; ++k) {
            if (bd->pal[i] == rgb565(kCloth[k]))
                gCurtain.pal[i] = rgb565(mix(c, kNight, kCloths[k])), gFront |= (uint16_t)(1u << i);
            if (bd->pal[i] == rgb565(kInFront[k])) gFront |= (uint16_t)(1u << i);
        }
    }
    return &gCurtain;
}

Stage::Stage(Canvas& cv) : cv_(cv) {
    memset(roof_, kBase - kTallest, sizeof roof_);
    const auto infront = [](int x, int y) {
        return gCurtain.px && gFront >> (gCurtain.px[y * (kAcross / 2) + x / 2] >> (x & 1) * 4 & 15) & 1;
    };
    for (int x = 0; x < kAcross; ++x) {
        int y = kEdge;
        while (y > kBase - kTallest && infront(x, y - 1)) --y;
        top_[x] = (High)rows(y);
        const int side = x < kSides ? x : kAcross - 1 - x;
        if (side >= kSides || !gCurtain.px) continue;
        // over the curtain's narrow part it hangs before the ridges again
        while (y > kBase - kTallest && !infront(x, y - 1)) --y;
        roof_[x >= kSides][side] = (uint8_t)y;
    }
}

int Stage::peak(int x, int h) const {
    const int side = x < kSides ? x : kAcross - 1 - x,
              most = rows(side < kSides ? kBase - roof_[x >= kSides][side] : kTallest);
    return h < most ? h : most;
}

void Stage::seen(uint32_t c, uint32_t lit) {
    // columns: hidden for this long, it is sent as two parts, which take less room in the frame's list
    constexpr int kGap = 5;
    const int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    int from = -1, last = -1;
    for (int x = 0; x <= kAcross; ++x) {
        const bool here = x < kAcross && hi[x] > lo[x];
        // a column more to each side, under what hides it
        if (from >= 0 && (x == kAcross || (here && x - last > kGap))) {
            const int first = from > 0 ? from - 1 : 0, end = last + 2 < kAcross ? last + 2 : kAcross;
            cv_.columns(rows(first), lo + first, hi + first, gColumns.pick + first, end - first, c, lit, kPx);
            from = -1;
        }
        if (here) {
            if (from < 0) from = x;
            last = x;
        }
    }
}

// Cut straight from column to column, but beside the curtain, whose edge is art pixels
void Stage::leads() {
    memset(gColumns.pick, 0, kAcross);
    memset(gColumns.pick + kSides, Canvas::kLeads, kAcross - 2 * kSides);
}

void Stage::band(const High* h, int thick, uint32_t c, int over) {
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int x = 0; x < kAcross; ++x) {
        const int high = peak(x, h[x]), y = kGround - high, to = high > over ? y + thick : y,
                  end = to < top_[x] ? to : top_[x];
        lo[x] = (int16_t)y;
        hi[x] = (int16_t)end;
    }
    leads();
    seen(c, c);
}

// The light of a crest: an art pixel along the flank that faces the sun. `y`: its rows
void Stage::rim(const High* y, const Paper& p) {
    // which way a flank faces, over so many columns; both under the sun
    constexpr int kLook = 4, kSun = kAcross / 2, kUnder = 14;
    leads();
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int x = 0; x < kAcross; ++x) {
        const int l = x > kLook ? x - kLook : 0, r = x + kLook < kAcross ? x + kLook : kAcross - 1, falls = y[r] - y[l];
        const bool turned = x >= p.lit0 && x < p.lit1,
                   sunny = p.rim > 1 ||
            (x < kSun - kUnder       ? falls >= kPx
                 : x > kSun + kUnder ? falls <= -kPx
                                     : true);
        const int l1 = x ? y[x - 1] : y[x], r1 = x + 1 < kAcross ? y[x + 1] : y[x], next = l1 > r1 ? l1 : r1;
        // art pixels
        int end = kGround - y[x] > rows(p.flat) && p.rim && (sunny || turned) ? y[x] + rows(turned ? 2 : 1) : y[x];
        if (end > y[x] && sunny && next > end) end = next;
        lo[x] = (int16_t)y[x];
        hi[x] = (int16_t)(end < top_[x] ? end : top_[x]);
        gColumns.pick[x] |= turned;
    }
    seen(p.edge, kLit);
}

// Where the shade at a sheet's foot begins: a third of its smoothed outline. `y`: its rows
void Stage::feet(const High* y, High* at) {
    constexpr int kWide = 9;
    int sum = 0;
    for (int i = -kWide; i <= kWide; ++i) sum += kGround - y[i < 0 ? 0 : i];
    for (int x = 0; x < kAcross; ++x) {
        at[x] = (High)(kGround - (sum + 3 * kWide) / (3 * (2 * kWide + 1)));   // a third, rounded
        sum += y[x > kWide ? x - kWide : 0] - y[x + kWide + 1 < kAcross ? x + kWide + 1 : kAcross - 1];
    }
}

void Stage::ridge(const High* h, const Paper& p) {
    constexpr int kCast = rows(2), kScrap = 4;   // the shadow thrown on it, px; pieces smaller than kScrap are left out
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    High y[kAcross], shade[kAcross];   // `shade`: first where the foot is
    for (int x = 0; x < kAcross; ++x) y[x] = (High)(kGround - peak(x, h[x]));
    feet(y, shade);
    for (int x = 0; x < kAcross;) {
        int end = x, tall = 0;
        for (; end < kAcross && y[end] < top_[end]; ++end) tall = top_[end] - y[end] > tall ? top_[end] - y[end] : tall;
        const bool scrap = end - x < kScrap || tall < rows(kScrap), small = tall < rows(2 * kScrap);
        // a small piece has no shadow on it
        const auto hidden = [&](int i) {
            if (i >= 0 && i < kAcross) shade[i] = small ? top_[i] : y[i];
        };
        if (end > x) hidden(x - 1);
        for (; x < end; ++x) {
            int cast = top_[x];
            for (const int i : {x - 1, x + 1})
                if (i >= 0 && i < kAcross && top_[i] < cast) cast = top_[i];
            cast = small ? top_[x] : cast - kCast;
            if (scrap) y[x] = top_[x];
            const int from = cast < shade[x] ? cast : shade[x];
            shade[x] = from > y[x] ? (High)from : y[x];
        }
        hidden(x++);
    }
    leads();
    for (int x = 0; x < kAcross; ++x) lo[x] = (int16_t)y[x], hi[x] = (int16_t)shade[x];
    seen(p.c, p.c);
    for (int x = 0; x < kAcross; ++x) lo[x] = (int16_t)shade[x], hi[x] = (int16_t)top_[x];
    const uint32_t dark = mix(kNight, p.c, p.calm ? kShade / 2 : kShade);
    seen(dark, dark);
    rim(y, p);
    for (int x = 0; x < kAcross; ++x)
        if (y[x] < top_[x]) top_[x] = y[x];
}

void Stage::front(const High* h, const Paper& p, float heat) {
    const uint32_t c = p.c;
    band(h, rows(kEdge), c);
    High y[kAcross], foot[kAcross];
    for (int x = 0; x < kAcross; ++x) y[x] = (High)(kGround - peak(x, h[x]));
    feet(y, foot);
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int x = 0; x < kAcross; ++x) {
        const int at = y[x] + rows(3) > foot[x] ? y[x] + rows(3) : foot[x];   // a low one keeps its own colour on top
        lo[x] = (int16_t)at;
        hi[x] = (int16_t)top_[x];
    }
    const uint32_t dark = mix(kNight, c, kShade);
    leads();
    seen(dark, dark);
    if (heat > 0.02f) {
        const int n = rows(nearest(1.0f + 5.0f * heat));
        band(h, 2 * n, mix(0xce3e2c, c, nearest(255.0f * unit(0.35f + heat))), rows(kFlat));
        band(h, n, mix(0xff963c, c, nearest(255.0f * unit(0.5f + heat))), rows(kFlat));
    }
    rim(y, p);
    for (int x = 0; x < kAcross; ++x)
        if (y[x] < top_[x]) top_[x] = y[x];
}

void Stage::keep(int k) {
    for (int i = 0; i < kAcross / kStep; ++i) {
        int at = rows(kEdge);
        for (int x = i * kStep; x <= (i + 1) * kStep && x < kAcross; ++x) at = top_[x] < at ? top_[x] : at;
        near_[k - 1][i] = (uint8_t)(at / kPx);
    }
}

void Stage::bank(const uint8_t* up, int middle, int k, uint32_t c) {
    constexpr int kCast = 2;
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    memset(gColumns.pick, 0, kAcross);
    for (int pass = 0; pass < 2; ++pass) {
        for (int x = 0; x < kAcross; ++x) {
            const int y = kGround - peak(x, rows(kBase - middle + up[x])),
                      foot = up[x] ? rows(middle + up[x] / 2 + (up[x] == 1)) : y, near = rows(near_[k - 1][x / kStep]);
            const int from = pass || foot < y ? y : foot,
                      end = up[x] == 0 ? from
                : pass == 0            ? foot + rows(up[x] > kCast ? kCast : up[x] - 1)
                                       : foot,
                      seen_ = end < near ? end : near;
            lo[x] = (int16_t)from;
            hi[x] = (int16_t)(seen_ > from ? seen_ : from);
            if (uint8_t* next = k < kBanks && up[x] ? &near_[k][x / kStep] : nullptr; next && y / kPx - kLand < *next)
                *next = (uint8_t)(y / kPx - kLand);
        }
        const uint32_t tone = pass ? c : 0x7c5c80;
        seen(tone, tone);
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

void cut(const float* a, int n, const Stand& s, High* h) {
    constexpr float kEnds = 2.0f;   // what ends before the curtain slopes to the stage
    memset(h, 0, kAcross * sizeof *h);
    const float each = (float)kAcross / (float)n * s.wide,
                first = 0.5f * ((float)kAcross - each * (float)(n - 1)) + (float)s.aside;
    const auto line = [&](float x0, float h0, float x1, float h1) {
        if (x1 < x0) {
            float t = x0;
            x0 = x1;
            x1 = t;
            t = h0;
            h0 = h1;
            h1 = t;
        }
        const int from = x0 <= 0.0f ? 0 : (int)ceilf(x0),
                  to = x1 >= (float)(kAcross - 1) ? kAcross - 1 : (int)floorf(x1);
        const float slope = x1 > x0 ? (h1 - h0) / (x1 - x0) : 0.0f;
        for (int x = from; x <= to; ++x) {
            const int at = nearest((h0 + slope * ((float)x - x0)) * (float)kPx);
            if (at > h[x]) h[x] = (High)(at < rows(kTallest) ? at : rows(kTallest));
        }
    };
    float x = first + s.lean * a[0], y = a[0];
    line(first - y / kEnds, 0.0f, x, y);
    for (int i = 1; i < n; ++i) {
        const float to = first + each * (float)i + s.lean * a[i];
        line(x, y, to, a[i]);
        x = to;
        y = a[i];
    }
    line(x, y, first + each * (float)(n - 1) + y / kEnds, 0.0f);
    constexpr int kSteep = rows(4);   // no walls
    for (int i = 1; i < kAcross; ++i)
        if (h[i] + kSteep < h[i - 1]) h[i] = (High)(h[i - 1] - kSteep);
    for (int i = kAcross - 1; i--;)
        if (h[i] + kSteep < h[i + 1]) h[i] = (High)(h[i + 1] - kSteep);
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

void bar(Canvas& cv, int y, uint32_t c, const High* h) {
    constexpr int kThick = 2, kFrom = 13, kTo = kAcross - 13, kHemRow = 24;
    const int top = y - kThick;
    if (top <= kHemRow) return;
    for (const int x : {40, kAcross - 41})
        for (int at = 22; at < top; at += 3) cv.fill(rows(x), rows(at), kPx, rows(at + 2 < top ? 2 : top - at), kHem);
    cv.fill(rows(kFrom - 1), rows(top - 1), rows(kTo - kFrom + 2), rows(kThick + 2), 0x140c1a);
    cv.fill(rows(kFrom), rows(top), rows(kTo - kFrom), rows(kThick), mix(kPaper, c, 40));
    cv.fill(rows(kFrom), rows(top), rows(kTo - kFrom), kPx, 0xffecaa);
    if (!h) return;
    const int reach = rows(kBase - y);
    for (int x = kFrom; x < kTo; ++x) {
        if (h[x] < reach) continue;
        int end = x;
        while (end < kTo && h[end] >= reach) ++end;
        cv.fill(rows(x - 2), rows(top - 1), rows(end - x + 4), rows(kThick + 2), 0xfffad6);
        x = end;
    }
}

void sparks(Canvas& cv, const High* h, float heat, uint32_t runMs) {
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
        for (int i = 0; i <= (int)(5.0f * heat); ++i) {
            const float q0 = t * (0.9f + 0.1f * (float)i) + (float)i * 0.31f + (float)j * 0.17f, q = q0 - floorf(q0);
            const int x = rows(at[j]) + nearest((float)((i * 37 % 23 - 11) * 6) * q),
                      y = kGround - h[at[j]] - 6 - nearest(q * (40.0f + 70.0f * heat) - 22.0f * q * q);
            const int s = i % 3 == 0 ? 2 * kPx : kPx;
            cv.fill(x, y, s, s, mix(0xec502c, 0xfff4b4, nearest(255.0f * q)),
                    nearest(255.0f * unit(4.0f * (1.0f - q))));
        }
}

void cats(Canvas& cv, const Moves& moves, float where, float dtMs) {
    struct Cat {
        float x, y, size;
        int tail;
    };
    // its foot under the stage's edge
    static constexpr Cat kCats[] = {{82.5f, 146.0f, 1.05f, 1}, {235.5f, 147.0f, 0.9f, -1}};
    static struct {
        float looks[2];
        uint32_t last;
        uint8_t hits;
    } kept;
    if (moves.past[0] < kept.last) ++kept.hits;
    kept.last = moves.past[0];
    const float turns = 1.0f - powf(0.78f, dtMs * 0.03f);   // by time: the same moment drawn again is the same picture
    constexpr int kWide = 36, kFoot = kEdge + 2;   // it hides the edge it sits on
    for (int i = 0; i < 2; ++i) {
        const Cat& k = kCats[i];
        const float s = k.size, want = fmaxf(-1.0f, fminf(1.0f, (where * (float)kAcross - k.x) * (1.0f / 90.0f)));
        kept.looks[i] += (want - kept.looks[i]) * turns;
        const float curls = 0.45f * scenes::swaying(moves.runMs, 2600, (float)i) *
            scenes::bout((moves.runMs + (uint32_t)i * 4300u) % 8600u, 500, 5700);
        for (const bool rim : {true, false}) {
            // `way`: 0 along the edge, a quarter turn up
            float x = k.x + (float)k.tail * 11.0f * s, y = (float)kEdge - 1.5f, way = 0.0f;
            for (int q = 0; q < 17; ++q) {   // art pixels of tail
                const float u = (float)q * 0.06f, thick = 3.4f - 1.2f * u;
                if (q > 10) way += 0.17f * (1.0f + 1.6f * curls);
                x += (float)k.tail * cosf(way);
                y -= sinf(way);
                const int more = rim ? kPx : 0, x0 = nearest((x - 0.5f * thick) * kPx) - more,
                          y0 = nearest((y - 0.5f * thick) * kPx) - more, side = nearest(thick * kPx) + 2 * more;
                const int foot = rows(kEdge);
                if (y0 < foot) cv.fill(x0, y0, side, y0 + side < foot ? side : foot - y0, rim ? kRim : kDark);
            }
        }
        const int ear = kept.hits % 7 == 2 + 3 * i ? (kept.hits & 8 ? 1 : -1) : 0;
        const float flick =
                        ear && moves.past[0] < 220u ? sinf(scenes::kPi * (float)moves.past[0] * (1.0f / 220.0f)) : 0.0f,
                    turned = 2.6f * kept.looks[i];
        int top[kWide + 2];
        for (int c = 0; c < kWide + 2; ++c) {
            const float d = ((float)c - 0.5f - 0.5f * (float)kWide) / s, body = fabsf(d + turned / s),
                        round_ = 1.0f - d * d * (1.0f / 68.9f);
            float y = body < 5.5f ? -13.0f
                : body < 12.5f    ? -13.0f + 0.857f * (body - 5.5f)
                                  : -7.0f + 1.75f * (body - 12.5f);
            if (round_ > 0.0f) y = fminf(y, -15.3f - 6.7f * sqrtf(round_));
            for (int q = -1; q <= 1; q += 2) {
                const float f = q == ear ? flick : 0.0f, tip = (float)q * (6.0f + 3.0f * f) + 1.2f * kept.looks[i],
                            tall = -26.0f + 4.0f * f, at = (float)q * 5.0f;
                const float up =
                    d < tip ? (d - (at - 4.0f)) / (tip - at + 4.0f) : ((at + 4.0f) - d) / (at + 4.0f - tip);
                if (up > 0.0f && up <= 1.0f) y = fminf(y, -18.0f + (tall + 18.0f) * up);
            }
            const int row = nearest(k.y + y * s);
            top[c] = row < kEdge ? row : kFoot;
        }
        int16_t *const lo = gColumns.a, *const hi = gColumns.b;
        memset(gColumns.pick, 0, kWide);
        for (const bool rim : {true, false}) {
            for (int c = 1; c <= kWide; ++c) {
                const int side = top[c - 1] < top[c + 1] ? top[c - 1] : top[c + 1],
                          edge = side < top[c] - 1 ? side : top[c] - 1;
                lo[c - 1] = (int16_t)rows(rim ? (edge < kEdge ? edge : kFoot) : top[c]);
                hi[c - 1] = (int16_t)rows(rim ? top[c] : kFoot);
            }
            cv.columns(nearest((k.x - 0.5f * (float)kWide + turned) * kPx), lo, hi, gColumns.pick, kWide,
                       rim ? kRim : kDark, kDark, kPx);
        }
    }
}

void sign(Canvas& cv, const char* whose, const char* what, uint32_t c) {
    constexpr int kTop = 25, kBottom = 37, kGap = 14;
    const Font& f = fonts::kDisplay700_22;
    const int wa = Canvas::measure(f, whose), wb = *what ? Canvas::measure(f, what) + kGap : 0;
    const int half = (wa + wb + 44) / (2 * kPx), x0 = rows(kAcross / 2 - half), w = rows(2 * half),
              h = rows(kBottom - kTop);
    for (const int x : {x0 + rows(5), x0 + w - rows(6)}) cv.fill(x, rows(19), kPx, rows(kTop - 19), kHem);
    cv.fill(x0 - kPx, rows(kTop) - kPx, w + 2 * kPx, h + 2 * kPx, 0x180c16);
    cv.fill(x0, rows(kTop), w, h, kHem);
    cv.fill(x0 + kPx, rows(kTop) + kPx, w - 2 * kPx, h - 2 * kPx, mix(c, 0x120a16, 56));
    const int left = kWidth / 2 - (wa + wb) / 2;
    cv.text(f, left, rows(kTop) + 3, whose, mix(0xfffae6, c, 90));
    if (*what) cv.text(f, left + wa + kGap, rows(kTop) + 3, what, 0xfff6e0);
}

}   // namespace theatre
}   // namespace gfx
