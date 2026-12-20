// Sandpile face: the pile seen from above, one block per cell, brighter the more grains it holds; a dammed
// cell (four or more, waiting for the release) is full and swells; the last grain's cell is ringed, and a wave
// throws dust (a ring round the square) for a 16th. The square is static between grains, so a frame changes one
// cell at a time while the pile loads and all of it only on a release: the cheap drawing design L19 asks for.
// The designed desert scene is the view stream's (U04); this face keeps the kernel's state legible.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "worlds/Q15Sine.h"
#include "worlds/Sandpile.h"

namespace worlds {
namespace sandpile {

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    const int n = s.n < 1 ? 1 : s.n > kSide ? kSide : s.n;   // a copy: clamp what we index with
    constexpr int kPad = 12;
    const int room = (a.w < a.h ? a.w : a.h) - 2 * kPad;
    const int pitch = room / n;
    if (pitch < 4) return;
    const int x0 = a.x + (a.w - pitch * n) / 2, y0 = a.y + (a.h - pitch * n) / 2;
    if (s.dust < cap::kTicksPerStep) c.stroke(x0 - 4, y0 - 4, pitch * n + 8, pitch * n + 8, 2, accent, true, 200 - s.dust * 6, 6);
    for (int r = 0; r < n; ++r)
        for (int x = 0; x < n; ++x) {
            const int v = cellAt(s, r, x);
            const bool dammed = v >= 4;
            const int inset = dammed ? 1 : 4;
            const int alpha = dammed ? 255 : 40 + 52 * v;
            c.fill(x0 + x * pitch + inset, y0 + r * pitch + inset, pitch - 2 * inset, pitch - 2 * inset, accent, alpha, pitch / 6);
        }
    const int ld = s.lastDrop % kSide, lr = s.lastDrop / kSide;
    if (ld < n && lr < n) c.stroke(x0 + ld * pitch, y0 + lr * pitch, pitch, pitch, 2, accent, false, 255, pitch / 6);
}

// ---- the WORLD page's scene (U04): the visual package's desert at dusk (worlds/sandpile/render.py), over its backdrop. The pile is 8 x 8 clay
// dunes in perspective under the gantry, each as tall as its cell's grains; a hopper pours onto the last grain's site, a toppling wave throws a
// dust puff there sized by the avalanche, HOLD strings a rope round the field that sags as the dam loads and lies on the sand while it
// releases, the sun sinks over the cycle, and heat shimmers over the critical crests while TENSION is high. A grain changes one dune: the
// cheap drawing L19 asks for. The lizard and the tumbleweed (Mischief) wait for V02's sprites.
namespace {
namespace A = gfx::art;
constexpr int kRows[kSide] = {268, 283, 303, 325, 349, 374, 400, 428};   // render.py ROWS, SPAN (Q4) and SCALE (Q8), field centre CX
constexpr int kSpan16[kSide] = {544, 649, 754, 859, 965, 1070, 1175, 1280};
constexpr int kCx = 440;
// A dune's place and shape (render.py dune_shape, rng(1000 + r * 8 + c), worked out): left x and base y (snapped), width and peak column in
// art px, and height per grain unit Q8 (SCALE times its own height factor).
struct Dune { int16_t x0, yb; uint8_t wa, pa; uint16_t hk; };
constexpr Dune kDune[kSide][kSide] = {
    {{303, 267, 13, 8, 97}, {339, 267, 11, 6, 131}, {366, 267, 14, 8, 107}, {399, 267, 13, 9, 121}, {432, 267, 11, 7, 106}, {468, 270, 12, 8, 120}, {504, 267, 12, 8, 99}, {531, 270, 14, 9, 97}},
    {{273, 285, 13, 9, 161}, {312, 282, 12, 8, 119}, {345, 282, 18, 13, 161}, {396, 282, 13, 7, 106}, {435, 285, 14, 9, 154}, {483, 282, 16, 11, 129}, {513, 282, 18, 11, 162}, {555, 282, 16, 9, 107}},
    {{243, 303, 17, 10, 157}, {300, 303, 21, 12, 159}, {339, 303, 20, 13, 174}, {384, 303, 17, 10, 175}, {444, 303, 15, 8, 166}, {477, 303, 21, 12, 124}, {519, 303, 18, 11, 162}, {570, 303, 21, 15, 169}},
    {{219, 324, 19, 13, 202}, {288, 324, 17, 10, 152}, {324, 324, 18, 12, 134}, {372, 324, 21, 15, 133}, {441, 324, 22, 16, 146}, {504, 327, 16, 10, 146}, {534, 324, 23, 17, 177}, {600, 327, 22, 13, 185}},
    {{198, 348, 27, 18, 210}, {258, 351, 27, 18, 202}, {333, 348, 19, 13, 228}, {366, 348, 25, 16, 230}, {432, 351, 23, 14, 150}, {489, 348, 24, 16, 187}, {555, 348, 22, 14, 180}, {627, 348, 23, 16, 214}},
    {{174, 375, 27, 16, 228}, {240, 375, 29, 20, 205}, {297, 372, 26, 15, 234}, {360, 372, 24, 14, 246}, {429, 375, 20, 14, 252}, {510, 372, 27, 19, 216}, {555, 375, 27, 17, 207}, {642, 375, 23, 16, 217}},
    {{141, 399, 33, 23, 200}, {201, 399, 31, 20, 254}, {279, 399, 33, 21, 186}, {375, 399, 24, 17, 197}, {429, 399, 27, 20, 276}, {513, 399, 31, 22, 192}, {567, 402, 27, 17, 255}, {663, 399, 29, 16, 219}},
    {{129, 426, 30, 21, 259}, {195, 429, 28, 18, 212}, {258, 426, 30, 20, 283}, {354, 426, 29, 20, 228}, {444, 426, 35, 21, 243}, {522, 429, 28, 17, 221}, {594, 426, 33, 24, 233}, {696, 429, 28, 18, 302}},
};
constexpr uint32_t kClayDk = 0x6a2e24, kClaySh = 0x9a4a32, kClay = 0xc8683e, kClayLit = 0xe48c56, kGrainC = 0xfff0b8, kStream = 0xf6dcae;
constexpr int kMaxArt = 40;          // the widest dune, in art px (kDune's widest is 35)
constexpr int kSunSteps = 16;
constexpr int kShimmerCols = 48;    // widest heat wave, screen columns
constexpr int kShimmerWaves = 2;
constexpr int kPuffBalls = 6;       // most balls in a dust puff
constexpr int kRopeCols = 200;      // longest rope span between posts, screen columns

int siteX(int r, int c) { return kCx + ((2 * c - 7) * kSpan16[r]) / 32; }   // render.py site_xy: CX + (c - 3.5) SPAN
int siteY(int r) { return kRows[r]; }

// sqrt(1 - t^p) of t in Q16, as a height fraction Q16; `p3` picks t^1.5 (the slip face) over t^2 (the windward side: render.py has 1.6 and 2.2).
int32_t profile(int32_t t, bool p3) {
    const int64_t tt = p3 ? ((int64_t)t * wmath::isqrt64((uint64_t)t << 16)) >> 16 : ((int64_t)t * t) >> 16;
    const int64_t r = tt >= 65536 ? 0 : 65536 - tt;
    return (int32_t)wmath::isqrt64((uint64_t)r << 16);
}

// One clay dune of h grain units (0..3) on display site (r, c); `crit` lights its crest grain. Returns the crest's y (for the shimmer).
int dune(gfx::Canvas& c, int r, int col, int h, bool crit) {
    const Dune& d = kDune[r][col];
    const int wa = d.wa > kMaxArt ? kMaxArt : d.wa, pa = d.pa;
    if (h <= 0) { c.fill(d.x0 + A::kPx * (wa / 4), d.yb - A::kPx, A::kPx * (wa / 2), A::kPx, kClaySh); return d.yb; }
    const int ha = (((6 + 12 * h) * d.hk) + 128 * A::kPx) / (256 * A::kPx) > 1 ? (((6 + 12 * h) * d.hk) + 128 * A::kPx) / (256 * A::kPx) : 1;
    int top[kMaxArt];   // per art column, the art rows of sand above the base
    for (int i = 0; i < wa; ++i) {
        const bool left = i <= pa;
        const int32_t t = left ? (int32_t)(((int64_t)(pa - i) << 17) / (2 * pa + 1)) : (int32_t)(((int64_t)(i - pa) << 17) / (2 * (wa - pa) - 1));
        top[i] = (ha * profile(t, !left) + 32768) >> 16;
    }
    int16_t ys[kMaxArt * A::kPx] = {};
    const int ox = d.x0 - A::kPx, yb = d.yb;
    // the body in the slip face's shade, outlined dark (the stroke is the outline: 3 px over the top edge); then the windward side lit below
    // the outline (its bottom row stays in shade), and the crest catching the sun: three curves, two bytes a column each
    for (int i = 0; i < wa; ++i) for (int q = 0; q < A::kPx; ++q) ys[i * A::kPx + q] = (int16_t)(yb - top[i] * A::kPx - 1);
    c.curve(d.x0, ys, wa * A::kPx, A::kPx, kClayDk, yb, kClaySh, 255);
    const int litW = (pa + 2 < wa ? pa + 2 : wa) * A::kPx;
    for (int i = 0; i < litW; ++i) ys[i] = (int16_t)(ys[i] + A::kPx);
    c.curve(d.x0, ys, litW, 1, kClay, yb - A::kPx, kClay, 255);
    const int c0 = pa / 4 + 1, c1 = pa + 1 < wa ? pa + 1 : wa;
    if (c1 > c0) {
        for (int i = c0 * A::kPx; i < c1 * A::kPx; ++i) ++ys[i];   // the middle of the top art row under the outline
        c.curve(d.x0 + c0 * A::kPx, ys + c0 * A::kPx, (c1 - c0) * A::kPx, A::kPx, kClayLit);
    }
    if (wa > 8 && ha > 3) c.fill(d.x0 + (pa / 2) * A::kPx, yb - (ha / 3 > 1 ? ha / 3 : 1) * A::kPx, 2 * A::kPx, A::kPx, kClaySh);
    c.fill(ox + 2 * A::kPx, yb, A::kPx * wa, A::kPx, 0x3a1a18, 70);
    const int crest = yb - top[pa < wa ? pa : wa - 1] * A::kPx;
    if (h >= 3) {
        c.fill(d.x0 + pa * A::kPx, crest - A::kPx, A::kPx, A::kPx, kGrainC);
        if (crit) A::disc(c, d.x0 + pa * A::kPx + 1, crest - A::kPx + 1, 9, kGrainC, 70);
    }
    return crest;
}

// Heat over a strained crest: two short stepped waves.
void shimmer(gfx::Canvas& c, int x, int y, int scale8) {
    const int w = A::snap(27 * scale8 / 256 + 6);
    int16_t ys[kShimmerCols];
    const int n = w < kShimmerCols ? w : kShimmerCols;
    for (int k = 0; k < kShimmerWaves; ++k) {
        const int x0 = A::snap(x - n / 2 + 6 * k);
        for (int i = 0; i < n; ++i) {
            const int col = x0 + i / A::kPx * A::kPx;
            ys[i] = (int16_t)(A::snap(y - 9 * k + (3 * wmath::sinQ15((uint32_t)(col * 683 + k * 1367) << 16) >> 15)) + 1);
        }
        c.curve(x0, ys, n, A::kPx, 0xf6c28a);
    }
}

// A dust puff of 3-6 pixel balls rising from (x, y), `size` px across: shade, body, a sunlit top.
void puff(gfx::Canvas& c, int x, int y, int size) {
    const int n = 3 + size / 14 > kPuffBalls ? kPuffBalls : 3 + size / 14;
    int bx[kPuffBalls], by[kPuffBalls], br[kPuffBalls];
    for (int k = 0; k < n; ++k) {
        const int side = 2 * k - (n - 1);   // -(n-1) .. n-1, in halves of the spread
        const uint32_t ang = (uint32_t)(0xC0000000u + (uint32_t)(side * 0x07A3D70A));   // -90 deg + (k - (n-1)/2) * 0.75 rad
        const int dist = size * (k % 2 ? 3 : 1) / 4;
        const int rr = size * (42 - 2 * (side < 0 ? -side : side)) / 100;
        bx[k] = x + (int)((int64_t)wmath::cosQ15(ang) * dist * 13 / 10 >> 15);
        by[k] = y + (int)((int64_t)wmath::sinQ15(ang) * dist * 8 / 10 >> 15) - size / 4;
        br[k] = rr > 4 ? rr : 4;
    }
    for (int k = 0; k < n; ++k) A::disc(c, bx[k] + 3, by[k] + 3, br[k], 0xc89468);
    for (int k = 0; k < n; ++k) A::disc(c, bx[k] - 1, by[k] - 1, br[k] * 86 / 100, 0xeccb98);
    for (int k = 0; k < n; ++k)
        if (br[k] > 9 && (k == n / 2 || k == (n - 1) / 2)) A::disc(c, bx[k] - br[k] * 3 / 10, by[k] - br[k] * 3 / 10, br[k] * 36 / 100, 0xfbe8c4);
}

// The sun, high at CYCLE and sinking through it (Q8 height).
void sun(gfx::Canvas& c, int h8) {
    const int x = 300 + 120 * (256 - h8) / 256, y = 205 - 110 * h8 / 256;
    A::disc(c, x, y, 39, 0xf8c070, 46);
    A::disc(c, x, y, 30, 0xfad890, 110);
    A::disc(c, x, y, 21, 0xfff0c0);
    c.fill(A::snap(x) - 6, A::snap(y) - 12, 6, 3, 0xffffff);
}

// HOLD's rope between the posts down each side of the field, sagging with the strain (Q8); while the dam releases it lies on the sand.
void rope(gfx::Canvas& c, int strain8, bool dropped) {
    static constexpr uint8_t kPost[] = {0, 2, 4, 6, 7};
    int16_t ys[kRopeCols];
    for (int side = -1; side <= 1; side += 2)
        for (int k = 0; k + 1 < (int)sizeof(kPost); ++k) {
            const int ra = kPost[k], rb = kPost[k + 1];
            int xa = kCx + side * 43 * kSpan16[ra] / 160 + side * 6 + 2, xb = kCx + side * 43 * kSpan16[rb] / 160 + side * 6 + 2;
            int ya = dropped ? kRows[ra] + 3 : kRows[ra] - (16 + 26 * (115 + 141 * ra / 7) / 256) + 4;
            int yb = dropped ? kRows[rb] + (rb == 7 ? 22 : 0) + 3 : kRows[rb] + (rb == 7 ? 22 : 0) - (16 + 26 * (115 + 141 * rb / 7) / 256) + 4;
            if (xa > xb) { const int tx = xa, ty = ya; xa = xb; ya = yb; xb = tx; yb = ty; }
            xa = A::snap(xa); xb = A::snap(xb);
            const int n = xb - xa < kRopeCols ? xb - xa : kRopeCols, span = xb - xa > 1 ? xb - xa : 1;
            const int sag = dropped ? 2 : 3 + strain8 * 15 / 256;
            for (int i = 0; i < n; ++i) {
                const int X = i / A::kPx * A::kPx + 1;
                const int bow = (int)((int64_t)sag * wmath::sinQ15((uint32_t)((uint64_t)X * 0x80000000u / (uint32_t)span)) >> 15);
                ys[i] = (int16_t)(A::snap(ya + (yb - ya) * X / span + bow) + 1);
            }
            c.curve(xa, ys, n, A::kPx, 0xf0d6a8);
        }
}

// The hopper on the gantry over a site, and its stream onto the dune; POUR (1..5) widens it and packs the falling grains.
void trickle(gfx::Canvas& c, int r, int col, int pour) {
    const int x = A::snap(siteX(r, col)), y = siteY(r), scale8 = 115 + 141 * r / 7;
    c.fill(x - 12, 69, 24, 6, 0x2c1418);                    // trolley
    c.fill(x - 9, 72, 18, 3, 0xc8845a);
    c.fill(x - 1, 75, 3, 12, 0xe6c48e);                     // its rope
    c.fill(x - 12, 87, 24, 15, 0x2c1418);                   // the funnel: outline, then the wood lit on the left
    c.fill(x - 9, 87, 18, 12, 0x6a3826);
    c.fill(x - 9, 87, 3, 12, 0xc8845a);
    c.fill(x - 6, 102, 12, 6, 0x2c1418);
    c.fill(x - 9, 84, 18, 3, kStream);                      // heaped sand
    const int top = 111, w = A::kPx * (1 + (pour >= 4)), bottom = y - 30 * scale8 / 256;
    if (bottom > top) c.fill(x - (w / 2 / A::kPx) * A::kPx, top, w, A::snap(bottom - top), kStream, 110);
    const int gap = 24 - 3 * pour > 9 ? 24 - 3 * pour : 9;
    for (int k = top + 6; k < y - 26 * scale8 / 256; k += gap) c.fill(x + A::kPx * ((k / 9) % 3 - 1), A::snap(k), A::kPx, A::kPx, kGrainC);
}
}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect a) {
    const State& s = *static_cast<const State*>(in.st);
    (void)a;   // the scene is laid out on the full screen, as its backdrop is
    const int n = s.n < 1 ? 1 : s.n > kSide ? kSide : s.n;   // a copy: clamp what we index with
    sun(c, 256 - (in.cycle * kSunSteps >> 16) * 256 / kSunSteps);
    const bool hold = holdBars(in.knobs[kHold]) > 0;
    if (hold) rope(c, (s.load > 48 ? 48 : s.load) * 256 / 48, s.hitsLeft > 0);
    const bool tense = in.readings[0] >= 0x8000;
    const int lo = (kSide - n) / 2;
    int shimmers = 0;
    for (int r = 0; r < n; ++r)
        for (int x = 0; x < n; ++x) {
            const int v = cellAt(s, r, x);
            const int crest = dune(c, lo + r, lo + x, v > 3 ? 3 : v, tense);
            if (v >= 3 && tense && shimmers < 6) { shimmer(c, siteX(lo + r, lo + x), crest - 12, 115 + 141 * (lo + r) / 7); ++shimmers; }
        }
    const int ld = s.lastDrop % kSide, lr = s.lastDrop / kSide;
    const int dr = lo + (lr < n ? lr : n / 2), dc = lo + (ld < n ? ld : n / 2);
    const uint32_t pq = pourQ8(in.knobs[kPour]);
    trickle(c, dr, dc, 1 + (int)(pq * 4 / 256));
    if (s.dust < cap::kTicksPerStep) puff(c, siteX(dr, dc), siteY(dr) - 6, 12 + (s.toppled > 34 ? 34 : s.toppled));
}

}   // namespace sandpile
}   // namespace worlds
