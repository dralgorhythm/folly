// Tombola face. Two drawings from one geometry: the small face (a hexagon outline, the beads, the gravity arrow, in any
// area) and the WORLD page's scene, an origami table
// (indigo linen, a terracotta board, a folded-paper hexagon, glazed clay beads, the crane on the rim).
// Design L19: the hexagon is fixed (it draws the same commands every frame, so it costs no tiles); what moves is the
// gravity arrow (it swings to each click), the beads, the struck wall and the crane's hop. A bead that strikes is ringed
// in the colour of the lane that plays it, and so is the wall it struck. The package turned
// the hexagon itself (100 tiles a click); turning gravity instead plays the same tumble for a fraction of that.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "gfx/Pets.h"
#include "worlds/Mine.h"
#include "worlds/Q15Sine.h"
#include "worlds/Tombola.h"

// Main-loop drawing, never in the audio path: compiled for size, as the firmware's other cold code is (firmware/CMakeLists.txt).
#if defined(__GNUC__) && !defined(__clang__)
#define FACE_COLD __attribute__((optimize("Os")))
#else
#define FACE_COLD
#endif

namespace worlds {
namespace tombola {
namespace {
namespace A = gfx::art;

// The scene's geometry, in page pixels (render.py: the board CX, CY; the hexagon RH).
constexpr int kCx = 420, kCy = 261, kRh = 144;
constexpr int kMaxCols = 2 * kRh + 2 * A::kPx;   // the widest shape a column fill draws
constexpr uint32_t kPaper[3] = {0xf4ead4, 0xe2d4b6, 0xcbb994};   // lit, middle, shaded facets
constexpr uint32_t kEdge = 0x6a5a44, kEdgeShade = 0x8a7a5e, kRust = 0xd8582e, kPin = 0xf4ead4;
constexpr uint32_t kDeep = 0x0e1322, kGlint = 0xfff4e0, kCream = 0xf0e6cf, kArrowHead = 0xd8705a, kArrowFold = 0xa84a3a, kCoffee = 0x5a3820, kRing = 0x8a6444;
constexpr uint32_t kBead[kMaxBalls] = {0xc4623e, 0x5a7aa4, 0xd4a03e, 0x6e9468, 0x8e5e86, 0xc87a8a, 0x66788e, 0xe0d2b0};   // the channel names
constexpr uint8_t kFacetTone[kEdges] = {2, 2, 1, 0, 0, 1};   // facet behind wall e, by how it faces the window (top left)
constexpr int kGlowTicks = kTicksPerBeat / 2;   // how long a struck wall glows
constexpr int kStruckTicks = cap::kTicksPerStep; // and how long the bead that struck it is ringed
constexpr int kSwingTicks = cap::kTicksPerStep / 2;   // how long the arrow takes to swing to a click
constexpr int kHopTicks = kTicksPerBeat;        // how long the crane stays up
constexpr int kCraneX = 591, kCraneY = 168;
constexpr int kTri = 3;           // a triangle's corners (facets, the arrow's head)
constexpr int kHopMarks = 3;      // motion ticks under the hopping crane
constexpr int kGlowWashes = 3;    // spark points along a struck wall

FACE_COLD uint32_t shade(uint32_t c, int k8) {
    return ((((c >> 16) & 255) * k8 >> 8) << 16) | ((((c >> 8) & 255) * k8 >> 8) << 8) | ((c & 255) * k8 >> 8);
}
FACE_COLD uint32_t lighten(uint32_t c, int k8) {
    auto ch = [&](int s) { const uint32_t v = (c >> s) & 255; return (v + ((255 - v) * (uint32_t)k8 >> 8)) << s; };
    return ch(16) | ch(8) | ch(0);
}

struct Pt { int x, y; };

// The hexagon's corners in an area of half-width r about (cx, cy): corner k at 60k degrees, y down.
FACE_COLD void corners(Pt* p, int cx, int cy, int r) {
    for (int k = 0; k < kEdges; ++k) {
        const uint32_t ph = (uint32_t)(((uint64_t)k << 32) / kEdges);
        p[k] = Pt{cx + (int)((int64_t)wmath::cosQ15(ph) * r >> 15), cy + (int)((int64_t)wmath::sinQ15(ph) * r >> 15)};
    }
}

// A convex polygon as one column fill on the art grid (render.py poly_px): per art column, the rows between its edges.
FACE_COLD void poly(gfx::Canvas& c, const Pt* p, int n, uint32_t col) {
    int x0 = p[0].x, x1 = p[0].x;
    for (int i = 1; i < n; ++i) { x0 = p[i].x < x0 ? p[i].x : x0; x1 = p[i].x > x1 ? p[i].x : x1; }
    x0 = A::snap(x0);
    const int w = A::snap(x1) - x0;
    if (w <= 0) return;
    const int cols = w > kMaxCols ? kMaxCols : w;
    int16_t lo[kMaxCols], hi[kMaxCols];
    uint8_t pick[kMaxCols] = {};
    for (int i = 0; i < cols; i += A::kPx) {
        const int x = x0 + i + A::kPx / 2;
        int top = 1 << 14, bot = -(1 << 14);
        for (int e = 0; e < n; ++e) {
            const Pt a = p[e], b = p[(e + 1) % n];
            if ((x < a.x && x < b.x) || (x > a.x && x > b.x) || a.x == b.x) continue;
            const int y = a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
            top = y < top ? y : top;
            bot = y > bot ? y : bot;
        }
        if (bot < top) top = bot = 0;
        for (int q = 0; q < A::kPx && i + q < cols; ++q) { lo[i + q] = (int16_t)A::snap(top); hi[i + q] = (int16_t)A::snap(bot); }
    }
    c.columns(x0, lo, hi, pick, cols, col, col);
}

// A straight stroke, art-pixel stepped: a fill when it is level, else one curve over its columns.
FACE_COLD void seg(gfx::Canvas& c, Pt a, Pt b, int t, uint32_t col) {
    if (a.x > b.x) { const Pt s = a; a = b; b = s; }
    const int xa = A::snap(a.x), xb = A::snap(b.x);
    if (xb - xa < A::kPx || a.y == b.y) {
        const int y0 = A::snap(a.y < b.y ? a.y : b.y), y1 = A::snap(a.y < b.y ? b.y : a.y);
        c.fill(xa - t / 2, y0 - t / 2, (xb - xa) + t, (y1 - y0) + t, col);
        return;
    }
    const int n = xb - xa > kMaxCols ? kMaxCols : xb - xa;
    int16_t ys[kMaxCols];
    for (int i = 0; i < n; ++i) ys[i] = (int16_t)A::snap(a.y + (b.y - a.y) * (i / A::kPx * A::kPx) / (xb - xa));
    c.curve(xa, ys, n, t, col);
}

FACE_COLD Pt toScreen(const Ball& b, int cx, int cy, int r) {
    const int x = b.x < -kRadius ? -kRadius : b.x > kRadius ? kRadius : b.x;   // a copy: clamp
    const int y = b.y < -kRadius ? -kRadius : b.y > kRadius ? kRadius : b.y;
    return Pt{cx + x * r / kRadius, cy + y * r / kRadius};
}

// Gravity's direction as a phase: the click it is on, or on its way there.
constexpr uint32_t kClick = (uint32_t)(0x100000000ull / 48), kQuarter = 0x40000000u;
uint32_t heading(const State& s) {
    const uint32_t ph = s.angle % 48 * kClick;
    if (s.turnAge >= kSwingTicks) return ph;
    const int left = (kSwingTicks - s.turnAge) * 256 / kSwingTicks;
    return ph - (uint32_t)(int32_t)((int64_t)s.turned * kClick * (left * left >> 8) >> 8);
}
// The direction `ph` as a vector of len px (0 = straight down).
FACE_COLD Pt along(uint32_t ph, int len) {
    return Pt{-(int)((int64_t)wmath::sinQ15(ph) * len >> 15), (int)((int64_t)wmath::cosQ15(ph) * len >> 15)};
}

// A glazed clay bead (render.py ball): contact shadow, a dark rim, the body up-left, a lit patch and a glint; speed lines
// trail a fast one. `ring`: the colour it has just struck in, or 0. `hoop`: the selected lane's colour on the bead it hears, or 0.
FACE_COLD void bead(gfx::Canvas& c, Pt p, int r, uint32_t col, int speedLines, int dir, uint32_t ring, uint32_t hoop) {
    for (int k = 1; k <= speedLines; ++k) c.fill(p.x - dir * (r + 3 + 9 * k) - 6, p.y - 6 + 3 * k, 12, 3, kEdgeShade, 200 - 40 * k);
    A::disc(c, p.x + 6, p.y + 6, r, kDeep, 90, true);
    if (hoop) {
        A::disc(c, p.x, p.y, r + 4 * A::kPx, hoop, 255, true);
        if (!ring) A::disc(c, p.x, p.y, r + 2 * A::kPx, kDeep, 255, true);   // a hoop, and full while it strikes
    }
    if (ring) A::disc(c, p.x, p.y, r + 2 * A::kPx, ring, 255, true);
    A::disc(c, p.x, p.y, r, shade(col, 140), 255, true);
    A::disc(c, p.x - 2, p.y - 2, r - 3, col, 255, true);
    A::disc(c, p.x - r / 3, p.y - r / 3, r / 3 + 1, lighten(col, 64), 255, true);
    c.fill(p.x - r / 2, p.y - r / 2, 3, 3, kGlint);
}

// The coral crane on the rim (render.py crane), its facets as column fills; on MISCHIEF it hops off.
FACE_COLD void crane(gfx::Canvas& c, int x, int y, bool hop) {
    if (hop) {
        c.fill(A::snap(x - 21), A::snap(y + 18), 45, 6, kDeep, 70);
        y -= 30;
        for (int k = 0; k < kHopMarks; ++k) c.fill(A::snap(x - 33 + k * 27), A::snap(y + 33), 15, 3, kCream, 180);
    } else {
        c.fill(A::snap(x - 24), A::snap(y + 15), 54, 6, kDeep, 90);
    }
    constexpr uint32_t kC = 0xe0705a, kCd = 0xa84a3a, kCl = 0xf4a088;
    struct Facet { int8_t p[kTri][2]; uint32_t col; };
    static constexpr Facet kFacets[] = {
        {{{-24, 4}, {20, 4}, {-2, 14}}, kCd}, {{{-14, 4}, {12, 4}, {-6, -30}}, kC}, {{{-6, -30}, {12, 4}, {2, 4}}, kCl},
        {{{12, 4}, {20, 4}, {30, -24}}, kC},  {{{30, -24}, {27, -19}, {38, -16}}, kCd}, {{{-24, 4}, {-12, 4}, {-34, -20}}, kCd},
    };
    for (const Facet& f : kFacets) {
        Pt p[kTri];
        for (int i = 0; i < kTri; ++i) p[i] = Pt{x + f.p[i][0] * 8 / 5, y + f.p[i][1] * 8 / 5};
        poly(c, p, kTri, f.col);
    }
}

// The gravity arrow from the hexagon's centre: a folded paper shaft with its shadow, and a coral head.
FACE_COLD void arrow(gfx::Canvas& c, int cx, int cy, uint32_t a, int len, int t) {
    const Pt tip = along(a, len), back = along(a, len - 4 * t), side = along(a + kQuarter, 3 * t);
    const Pt wide = along(a + kQuarter, t);
    const Pt shaft[] = {{cx - wide.x, cy - wide.y}, {cx + wide.x, cy + wide.y}, {cx + back.x + wide.x, cy + back.y + wide.y}, {cx + back.x - wide.x, cy + back.y - wide.y}};
    poly(c, shaft, sizeof shaft / sizeof shaft[0], kArrowFold);
    const Pt head[kTri] = {{cx + tip.x, cy + tip.y}, {cx + back.x + side.x, cy + back.y + side.y}, {cx + back.x - side.x, cy + back.y - side.y}};
    poly(c, head, kTri, kArrowHead);
}

FACE_COLD int speedOf(const Ball& b, int vRef) {
    const int v = (b.vx < 0 ? -b.vx : b.vx) + (b.vy < 0 ? -b.vy : b.vy);
    return vRef > 0 ? (v * 3 / vRef > 3 ? 3 : v * 3 / vRef) : 0;
}
}   // namespace

FACE_COLD void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    const int r = (a.w < a.h ? a.w : a.h) / 2 - 12;
    if (r <= 8) return;
    const int cx = a.x + a.w / 2, cy = a.y + a.h / 2;
    Pt p[kEdges];
    corners(p, cx, cy, r);
    const bool glow = s.hitAge < kGlowTicks;
    for (int e = 0; e < kEdges; ++e) seg(c, p[e], p[(e + 1) % kEdges], glow && s.hitEdge == e ? 6 : 3, glow && s.hitEdge == e ? kRust : accent);
    arrow(c, cx, cy, heading(s), r / 3, A::kPx);
    const int n = s.n < 1 ? 1 : s.n > kMaxBalls ? kMaxBalls : s.n;
    for (int i = 0; i < n; ++i) {
        const Pt q = toScreen(s.b[i], cx, cy, r);
        const int d = 2 * (ballRadius(i) * r / kRadius) + 2;
        c.fill(q.x - d / 2, q.y - d / 2, d, d, kBead[i], 255, d / 2);
    }
}

FACE_COLD void face(const FaceIn& in, gfx::Canvas& c, WorldRect a) {
    const State s = atRest<State>(in, kDesc);
    (void)a;   // the scene is laid out on the full screen, as its backdrop is
    Pt p[kEdges];
    corners(p, kCx, kCy, kRh);
    for (int e = 0; e < kEdges; ++e) {   // the folded facets, then the shadow band under the shaded walls
        const Pt tri[kTri] = {{kCx, kCy}, p[e], p[(e + 1) % kEdges]};
        poly(c, tri, kTri, kPaper[kFacetTone[e]]);
    }
    for (int e = 0; e < kEdges; ++e)
        if (kFacetTone[e] == 2) seg(c, Pt{p[e].x + 3, p[e].y + 3}, Pt{p[(e + 1) % kEdges].x + 3, p[(e + 1) % kEdges].y + 3}, A::kPx, kEdgeShade);
    const bool glow = s.hitAge < kGlowTicks;
    const int hitEdge = s.hitEdge < kEdges ? s.hitEdge : 0;
    const int n = s.n < 1 ? 1 : s.n > kMaxBalls ? kMaxBalls : s.n;
    uint32_t wall = kEdgeShade;   // the struck wall's colour: the lane of the bead that struck it last (plain when none plays it)
    for (int i = 0; i < n; ++i)
        if (s.b[i].edge == hitEdge && s.b[i].quiet == s.hitAge && in.lane[i]) wall = in.lane[i];
    for (int e = 0; e < kEdges; ++e) {
        const Pt u = p[e], v = p[(e + 1) % kEdges];
        if (glow && e == hitEdge) {
            const int hard = s.hitVel >= 92;
            for (int q = 1; q <= kGlowWashes; ++q) {   // sparks thrown off the struck wall, outward (soft washes read as bubbles)
                const int mx = u.x + (v.x - u.x) * q / (kGlowWashes + 1), my = u.y + (v.y - u.y) * q / (kGlowWashes + 1);
                const int ox = (mx - kCx) * (9 + 6 * hard) / kRh, oy = (my - kCy) * (9 + 6 * hard) / kRh;   // a step outward, longer when hard
                c.fill(A::snap(mx + ox), A::snap(my + oy), A::kPx, A::kPx, wall);
                c.fill(A::snap(mx + 2 * ox), A::snap(my + 2 * oy), A::kPx, A::kPx, kGlint, 200);
            }
            seg(c, u, v, hard ? 3 * A::kPx : 2 * A::kPx, wall);
        } else {
            seg(c, u, v, 2 * A::kPx, kEdge);
        }
    }
    for (int k = 0; k < kEdges; ++k) {
        c.fill(A::snap(p[k].x) - 6, A::snap(p[k].y) - 6, 15, 15, kEdge);
        c.fill(A::snap(p[k].x) - 3, A::snap(p[k].y) - 3, 6, 6, kPin);
    }
    arrow(c, kCx, kCy, heading(s), kRh / 2, 2 * A::kPx);
    for (int i = 0; i < n; ++i) {
        const Ball& b = s.b[i];
        bead(c, toScreen(b, kCx, kCy, kRh), ballRadius(i) * kRh / kRadius, kBead[i], speedOf(b, s.vRef), b.vx < 0 ? -1 : 1,
             b.quiet < kStruckTicks ? in.lane[i] : 0, i == in.channel ? mineIn(in) : 0);
    }
    if (in.channel >= n && in.channel < kMaxBalls) {   // the bead the lane hears is not in the drum (BALLS): it waits on the cloth
        constexpr Pt kWaits{654, 402};
        bead(c, kWaits, ballRadius(in.channel) * kRh / kRadius, kBead[in.channel], 0, 1, 0, mineIn(in));
    }
    if (glow) {   // the table shakes: a ring goes out in the coffee
        constexpr int kX = 118, kY = 166, kSteps = 3;
        const int r = (3 + 2 * (s.hitAge * kSteps / kGlowTicks)) * A::kPx;
        A::disc(c, kX, kY, r, kRing);
        A::disc(c, kX, kY, r - A::kPx, kCoffee);
    }
    crane(c, kCraneX, kCraneY, s.hop < kHopTicks);
    if (in.pets) {   // Tiny asleep on the cloth, breathing
        constexpr int kX = 648, kY = 285, kBreathMs = 1700;
        in.pets->draw(c, gfx::pets::kTinyCurled, in.pets->moves.runMs / kBreathMs % 2, kX, kY);
    }
}

}   // namespace tombola
}   // namespace worlds
