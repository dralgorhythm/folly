#include "gfx/Splash.h"

#include "gfx/Backdrop.h"

// The live half of the start-up picture: everything here is a fill on the 3 px art grid, so it sits in the baked scenery as one craft.
namespace gfx {
namespace {

using namespace splash;

constexpr uint32_t kPondC = 0x0F1724;   // the scenery's water (tools/art/splash.py P["POND"])
constexpr uint32_t kMoonLit = 0xE8DEC6, kMoonDark = 0x242B40, kMoonRim = 0x343C56, kCrater = 0xCFC5AD, kGlade = 0xC9C0A8;
constexpr uint32_t kCast = 0x0B0D11, kRim = 0x6E675C, kRimLit = 0xB7AE9A, kFace = 0x1E1C1F, kUnlit = 0x37343A;
constexpr int kMoonX = 282, kMoonY = 24, kMoonR = 9;

void cell(Canvas& cv, int x, int y, int w, int h, uint32_t c, int alpha = 255) {
    if (w > 0 && h > 0) cv.fill(x * kArt, y * kArt, w * kArt, h * kArt, c, alpha);
}

int isqrt(int v) {
    int r = 0;
    while ((r + 1) * (r + 1) <= v) ++r;
    return r;
}

// a disc of art px whose centres lie in radius r (+ half a px), one fill per run of equal rows
void disc(Canvas& cv, int cx, int cy, int r, uint32_t c, int alpha) {
    int runY = -r, runW = -1;
    for (int y = -r; y <= r + 1; ++y) {
        int w = 0;
        if (y <= r) {
            const int dy = 2 * y + 1;
            while (w <= r && (2 * w + 1) * (2 * w + 1) + dy * dy <= 4 * r * r + 2) ++w;
        }
        if (w != runW) {
            if (runW > 0) cell(cv, cx - runW, cy + runY, 2 * runW, y - runY, c, alpha);
            runY = y;
            runW = w;
        }
    }
}

// the lit fraction, 0..256
int drawMoon(Canvas& cv, uint8_t phase) {
    const int c = kCos[phase];
    disc(cv, kMoonX, kMoonY, kMoonR + 4, kMoonRim, 128);
    for (int y = -kMoonR; y < kMoonR; ++y) {
        const int w = isqrt(4 * kMoonR * kMoonR - (2 * y + 1) * (2 * y + 1)) / 2;
        if (w <= 0) continue;
        cell(cv, kMoonX - w, kMoonY + y, 2 * w, 1, kMoonDark);
        const int t = w * c / 256;   // the terminator, from the centre
        const int a = phase < 128 ? t : -w, b = phase < 128 ? w : -t;
        cell(cv, kMoonX + a, kMoonY + y, b - a, 1, kMoonLit);
    }
    if (phase > 31 && phase < 225) {   // two craters, where the light reaches them
        const int crater[2][3] = {{-4, -3, 2}, {3, 5, 1}};   // count-ok: two craters drawn, (dx, dy, r) each
        for (const auto& k : crater) {
            const int dx = k[0];
            const bool lit = phase < 128 ? dx * 256 >= kMoonR * c : dx * 256 <= -kMoonR * c;
            if (lit) disc(cv, kMoonX + dx, kMoonY + k[1], k[2], kCrater, 255);
        }
    }
    return (256 - c) / 2;
}

// the moon's path on the water: broken dashes under it, as wide as the moon is lit
void drawGlade(Canvas& cv, int frac) {
    if (frac < 10) return;
    int k = 0;
    for (int y = kWaterY + 2; y < kRows; y += 3, ++k) {
        const Span sp = kPond[y - kWaterY];
        if (sp.r <= sp.l) continue;
        const int half = (30 + 9 * k) * (35 * 256 + 65 * frac) / (10 * 100 * 256);
        const uint32_t col = k < 6 ? kGlade : mix(kPondC, kGlade, 140);
        for (int x = kMoonX - half; x < kMoonX + half; x += 5)
            if ((x * 13 + y * 7) % 11 < 6 && x >= sp.l && x + 3 <= sp.r) cell(cv, x, y, 3, 1, col);
    }
}

uint32_t emblemColour(const Stone& st, bool on, int kind) {   // kind 0 fill, 1 lit edge, 2 dark lamp
    const uint32_t base = on ? st.colour : kUnlit;
    return kind == 0 ? base : kind == 1 ? mix(base, 0xFFFFFF, 140) : mix(base, kFace, 77);
}

// The runs of one emblem row: f(column, length, kind), kind 0 the colour, 1 its lit edge, 2 a dark lamp
template <typename F>
void runs(const EmblemRow& row, F f) {
    auto kindAt = [&](int k) { return (row.fill >> k & 1) ? 0 : (row.lit >> k & 1) ? 1 : (row.dark >> k & 1) ? 2 : -1; };
    for (int k = 0; k < kEmblem;) {
        const int kind = kindAt(k);
        int n = 1;
        while (k + n < kEmblem && kindAt(k + n) == kind) ++n;
        if (kind >= 0) f(k, n, kind);
        k += n;
    }
}

// One row of a stone, r = -1..kStone (the cast shadow rings it), drawn at art row y shifted by dx, kept inside [l, rgt), each colour
// passed through `tint`. Used for the reflection, where every other row is drawn on its own.
template <typename Tint>
void stoneRow(Canvas& cv, const Stone& st, bool on, int r, int y, int dx, int l, int rgt, Tint tint) {
    auto put = [&](int x, int w, uint32_t c) {
        x += dx;
        if (x < l) { w -= l - x; x = l; }
        if (x + w > rgt) w = rgt - x;
        cell(cv, x, y, w, 1, tint(c));
    };
    const int x0 = st.x;
    if (r < 0 || r >= kStone) { put(x0 - 1, kStone + 2, kCast); return; }
    put(x0 - 1, 1, kCast);
    put(x0 + kStone, 1, kCast);
    if (r == 0) { put(x0, kStone, kRimLit); return; }
    put(x0, 1, kRim);
    put(x0 + kStone - 1, 1, kRimLit);
    if (r == kStone - 1) { put(x0 + 1, kStone - 2, kRim); return; }
    put(x0 + 1, kStone - 2, kFace);
    const int er = r - 2;
    if (er < 0 || er >= kEmblem) return;
    runs(st.rows[er], [&](int k, int n, int kind) { put(x0 + 2 + k, n, emblemColour(st, on, kind)); });
}

void drawStone(Canvas& cv, const Stone& st, bool on) {
    const int x0 = st.x, y0 = st.y;
    if (on) disc(cv, x0 + kStone / 2, y0 + kStone / 2, 13, st.colour, 40);   // its glow on the night
    cell(cv, x0 - 1, y0 - 1, kStone + 2, kStone + 2, kCast);
    cell(cv, x0, y0, kStone, kStone, kRim);
    cell(cv, x0, y0, kStone, 1, kRimLit);
    cell(cv, x0 + kStone - 1, y0, 1, kStone, kRimLit);
    cell(cv, x0 + 1, y0 + 1, kStone - 2, kStone - 2, kFace);
    for (int er = 0; er < kEmblem; ++er)
        runs(st.rows[er], [&](int k, int n, int kind) { cell(cv, x0 + 2 + k, y0 + 2 + er, n, 1, emblemColour(st, on, kind)); });
}

// The stone mirrored at the waterline: every other row, rippled, half way to the water's colour, inside the pond
void drawReflection(Canvas& cv, const Stone& st, bool on) {
    for (int r = -1; r <= kStone; ++r) {
        const int ry = 2 * kWaterY - (st.y + r);
        if (ry <= kWaterY || ry >= kRows || (ry - kWaterY) % 2) continue;
        const Span sp = kPond[ry - kWaterY];
        if (sp.r <= sp.l) continue;
        stoneRow(cv, st, on, r, ry, kRipple[ry - kWaterY], sp.l, sp.r, [](uint32_t c) { return mix(c, kPondC, 128); });
    }
}

const Backdrop& scenery() {
    static Backdrop bd;
    static bool parsed = Backdrop::parse(kScenery, kSceneryBytes, bd);
    (void)parsed;
    return bd;
}

}  // namespace

void drawSplash(Canvas& cv, const SplashState& s) {
    cv.begin(scenery());
    drawGlade(cv, drawMoon(cv, s.phase));
    bool on[kStoneCount] = {};
    for (int i = 0; i < s.lit && i < kStoneCount; ++i) on[kLightOrder[i]] = true;
    for (int i = 0; i < kStoneCount; ++i) drawReflection(cv, kStones[i], on[i]);
    for (int i = 0; i < kStoneCount; ++i) drawStone(cv, kStones[i], on[i]);
}

}  // namespace gfx
