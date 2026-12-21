// Traffic face: the ring road as a stadium, one mark per car round it (red while it brakes or stands), the flags as
// ticks across the road that flash when a car passes, and the sheep (Mischief) as a pale mark in front of the car that
// braked for it. Cars move a cell a step, so a frame changes only the marks: the cheap drawing design L19 asks for.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "worlds/Traffic.h"

namespace worlds {
namespace traffic {

namespace {
namespace A = gfx::art;

int clampRoad(int L) { return L < kMinRoad ? kMinRoad : L > kMaxRoad ? kMaxRoad : L; }
int clampCars(int n) { return n < 0 ? 0 : n > kMaxCars ? kMaxCars : n; }
bool stopped(uint8_t v) { return (v & kSpeedMask) == 0 || (v & kBraked); }

// A point at `q` (Q16 of the way round) on a stadium inside (x, y, w, h): along the top left to right, round the right
// end, back along the bottom, round the left end.
void stadium(int x, int y, int w, int h, uint32_t q, int& px, int& py) {
    const int r = h / 2, straight = w - h > 0 ? w - h : 0;
    const uint32_t per = (uint32_t)(2 * straight + 4 * r);   // half-ends as two straight-ish legs of 2r each: cheap and readable
    const uint32_t s = (uint32_t)(((uint64_t)q * per) >> 16);
    if (s < (uint32_t)straight) { px = x + r + (int)s; py = y; return; }
    if (s < (uint32_t)(straight + 2 * r)) { const int k = (int)s - straight; px = x + w - r + (k < r ? k : 2 * r - k) * 3 / 4; py = y + k; return; }
    if (s < (uint32_t)(2 * straight + 2 * r)) { px = x + w - r - ((int)s - straight - 2 * r); py = y + h; return; }
    const int k = (int)s - 2 * straight - 2 * r;
    px = x + r - (k < r ? k : 2 * r - k) * 3 / 4;
    py = y + h - k;
}
}   // namespace

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    constexpr int kPad = 12;
    const int x = a.x + kPad, y = a.y + kPad, w = a.w - 2 * kPad, h = a.h - 2 * kPad;
    if (w < 24 || h < 12) return;
    const int L = clampRoad(s.road), n = clampCars(s.n);
    c.stroke(x, y, w, h, 2, accent, true, 90, h / 2);
    const int flags = s.flags < 1 ? 1 : s.flags > (int)kChannels ? (int)kChannels : (int)s.flags;
    for (int j = 0; j < flags; ++j) {   // the flags across the road; one that waved in the last 16th is bright
        int fx, fy;
        stadium(x, y, w, h, (uint32_t)flagCell(j, flags, L) * 65536u / (uint32_t)L, fx, fy);
        c.fill(fx - 2, fy - 10, 4, 20, accent, s.wave[j] < cap::kTicksPerStep ? 255 : 70);
    }
    for (int i = 0; i < n; ++i) {
        int px, py;
        stadium(x, y, w, h, (uint32_t)(s.pos[i] % L) * 65536u / (uint32_t)L, px, py);
        const bool red = stopped(s.vel[i]);
        c.fill(px - 4, py - 4, 8, 8, red ? 0xE04030 : accent, 255, 4);
    }
    if (s.sheepAge < 4 && s.sheep < n) {
        int px, py;
        stadium(x, y, w, h, (uint32_t)((s.pos[s.sheep] + 1) % L) * 65536u / (uint32_t)L, px, py);
        c.fill(px - 5, py - 5, 10, 10, 0xF2E6CA, 220, 5);
    }
}

// ---- the WORLD page's scene: the visual package's felt countryside (worlds/traffic/render.py), over its backdrop. The ring
// road is the two straights, left to right along the top, right to left along the bottom, through the tunnels at the ends.
// Flags hang on the baked poles, and the road between them is stretched so a car reaches a flag on the tick it sounds.
// ROAD is the stitches, LIMIT the chevrons on the sign, a braking or standing car shows its brake glow (TENSION), and the
// sheep steps out in front of the car that braked at random (Mischief). The cars are die-cut magnets drawn in fills.
namespace {
constexpr int kTopY = 146, kBotY = 384, kRx0 = 96, kRx1 = 868;   // render.py TOP_Y, BOT_Y, RX0, RX1
constexpr int kStraight = kRx1 - kRx0, kRing = 2 * kStraight;    // the ring's length on screen
constexpr int kRoadHalf = 34;
// The four baked poles in the order a car meets them, as screen-ring positions, and each flag's felt colour.
constexpr int kPoleS[kChannels] = {250 - kRx0, 640 - kRx0, kStraight + (kRx1 - 740), kStraight + (kRx1 - 420)};
constexpr uint32_t kFlagCol[kChannels] = {0xe0b040, 0xd8604a, 0x8a5aaa, 0x4a8ac0};
constexpr uint32_t kCarCol[] = {0xd8604a, 0x4a7ab0, 0xe0b040, 0x5aa08a, 0xe08a3a, 0xece0c8, 0x8a5aaa, 0x6a8a4a, 0xc84a6a};
constexpr int kCarCols = sizeof(kCarCol) / sizeof(kCarCol[0]);
constexpr int kChimeArcs = 2;   // dotted arcs a waving flag rings
constexpr uint32_t kCream = 0xf2e6ca, kInk = 0x1c1816, kGlass = 0x2a3040;

// The pole flag j of `flags` hangs on: spread over the four, in ring order.
int poleOf(int j, int flags) { return j * kChannels / flags; }

// Screen-ring position (0..kRing) of road position p (Q8 cells): piecewise linear between the flags in use, so each flag's
// cell lands on its pole.
int ringOf(int p8, int L, int flags) {
    const int L8 = L << 8;
    p8 = ((p8 % L8) + L8) % L8;
    int prev = flags - 1;
    for (int j = 0; j < flags; ++j) {   // the last flag at or before p (cyclically)
        if ((flagCell(j, flags, L) << 8) <= p8) prev = j;
    }
    const int next = prev + 1 < flags ? prev + 1 : 0;
    const int c0 = flagCell(prev, flags, L) << 8, c1 = flagCell(next, flags, L) << 8;
    const int s0 = kPoleS[poleOf(prev, flags)], s1 = kPoleS[poleOf(next, flags)];
    const int dc = ((c1 - c0) % L8 + L8) % L8 ? ((c1 - c0) % L8 + L8) % L8 : L8;   // one flag: the whole ring
    const int ds = ((s1 - s0) % kRing + kRing) % kRing ? ((s1 - s0) % kRing + kRing) % kRing : kRing;
    const int along = ((p8 - c0) % L8 + L8) % L8;
    return (s0 + (int)((int64_t)along * ds / dc)) % kRing;
}

void spot(int s, int& x, int& y, int& dir) {
    if (s < kStraight) { x = kRx0 + s; y = kTopY; dir = 1; }
    else { x = kRx1 - (s - kStraight); y = kBotY; dir = -1; }
}

// The kit's pixel disc, out of line: four calls share one copy (FLASH).
__attribute__((noinline)) void disc(gfx::Canvas& c, int x, int y, int r, uint32_t col, int alpha = 255) { A::disc(c, x, y, r, col, alpha); }

// A sprite as a table of rects in screen px from its top-left, drawn facing right and mirrored across kSpriteW facing left; a colour
// is a slot of the sprite's palette (one table walk, not a call per rect: the scene's code is FLASH, and FLASH is tight).
struct Part { int8_t x, y, w, h; uint8_t colour, alpha, radius, still; };   // still: not mirrored (the shadow falls down-right either way)
constexpr int kSpriteW = 63;
void sprite(gfx::Canvas& c, int x0, int y0, int dir, const Part* p, int n, const uint32_t* pal) {
    for (int i = 0; i < n; ++i) {
        const int x = dir > 0 || p[i].still ? p[i].x : kSpriteW - p[i].x - p[i].w;
        c.fill(x0 + x, y0 + p[i].y, p[i].w, p[i].h, pal[p[i].colour], p[i].alpha, p[i].radius);
    }
}

// A die-cut magnet car, top down, 21 x 13 art px: shadow, tyres, cream border, body with lit and shaded edges, roof, glass, lights.
enum CarInk : uint8_t { kShadowInk, kTyre, kDie, kBody, kLit, kShade, kGlassInk, kHead, kTail };
constexpr Part kCar[] = {
    {6, 9, 60, 33, kShadowInk, 100, 0, 1}, {9, 0, 12, 39, kTyre, 255, 0, 0}, {39, 0, 12, 39, kTyre, 255, 0, 0},
    {0, 6, 63, 27, kDie, 255, 3, 0}, {3, 6, 57, 27, kBody, 255, 0, 0}, {6, 6, 51, 3, kLit, 80, 0, 0}, {6, 30, 51, 3, kShade, 70, 0, 0},
    {21, 12, 18, 15, kLit, 40, 0, 0}, {42, 9, 6, 21, kGlassInk, 255, 0, 0}, {12, 12, 6, 15, kGlassInk, 255, 0, 0},
    {57, 9, 3, 3, kHead, 255, 0, 0}, {57, 27, 3, 3, kHead, 255, 0, 0}, {3, 9, 3, 3, kTail, 255, 0, 0}, {3, 27, 3, 3, kTail, 255, 0, 0},
};
void car(gfx::Canvas& c, int x, int y, int dir, uint32_t col, bool braking) {
    if (braking)   // two red streaks off the tail lights (a soft disc read as a bubble)
        for (int k = 0; k < 2; ++k) {   // count-ok: the car's two tail lights
            const int ty = A::snap(y) - 18 + (k ? 27 : 9);
            c.fill(dir > 0 ? A::snap(x) - 30 - 15 : A::snap(x) + 30, ty, 15, A::kPx, 0xff3020, 150);
            c.fill(dir > 0 ? A::snap(x) - 30 - 27 : A::snap(x) + 45, ty, 12, A::kPx, 0xff3020, 70);
        }
    const uint32_t pal[] = {0x1a1a14, kInk, kCream, col, 0xffffff, 0x000000, kGlass, 0xfff0c0, braking ? 0xff4030u : 0x7a2a22u};
    sprite(c, A::snap(x) - 30, A::snap(y) - 18, dir, kCar, sizeof kCar / sizeof kCar[0], pal);
}

// A felt flag on pole p: flat at rest; rippled, with two dotted chime arcs, for a 16th after a car passes it.
void flag(gfx::Canvas& c, int p, bool wave) {
    int x, y, dir;
    spot(kPoleS[p], x, y, dir);
    const int fy = dir > 0 ? A::snap(kTopY - kRoadHalf - 42) : A::snap(kBotY + kRoadHalf + 6), fx = A::snap(x) + 3;
    const uint32_t col = kFlagCol[p];
    c.fill(fx + 3, fy + 3, 27, 12, 0x1a1a14, 70);
    if (wave) {
        static constexpr uint8_t kRow[] = {3, 6, 9, 8, 6};   // render.py's rippled rows, art px wide
        for (int r = 0; r < (int)sizeof kRow; ++r) c.fill(fx, fy + r * A::kPx, kRow[r] * A::kPx, A::kPx, col);
        c.fill(fx, fy, 9, 3, 0xffffff, 80);
        for (int k = 0; k < kChimeArcs; ++k) {   // the chime: dotted arcs to the right
            const int rr = 15 + 9 * k;
            static constexpr int8_t kArc[][2] = {{-7, -5}, {-4, -3}, {0, 0}, {4, 3}, {7, 5}};   // cos, sin of -0.7..0.7 rad, Q3 of the radius: (cos ~ 1)
            for (const auto& q : kArc) c.fill(A::snap(x + 30 + rr - (q[0] < 0 ? -q[0] : q[0]) / 3), A::snap(fy + 6 + rr * q[1] / 8), 3, 3, kCream, 220 - 70 * k);
        }
    } else {
        c.fill(fx, fy, 27, 12, col);
        c.fill(fx, fy, 27, 3, 0xffffff, 80);
    }
}

// LIMIT: the felt speed sign, a 3 px chevron per cell a step.
void sign(gfx::Canvas& c, int lim) {
    constexpr int x = 600, y = kTopY + kRoadHalf + 21;
    disc(c, x + 4, y + 4, 18, 0x1a1a14, 80);
    disc(c, x + 1, y + 1, 18, 0xc8402e);
    disc(c, x + 1, y + 1, 12, kCream);
    for (int k = 0; k < lim; ++k) {
        const int cx = A::snap(x - (lim - 1) * 9 / 2 + k * 9);
        c.fill(cx - 3, A::snap(y) - 6, 6, 3, 0x2a2a2a);
        c.fill(cx, A::snap(y) - 3, 3, 6, 0x2a2a2a);
        c.fill(cx - 3, A::snap(y) + 3, 6, 3, 0x2a2a2a);
    }
}

// ROAD: one cream stitch per cell along the road's centre (the ring shared by both straights).
void stitches(gfx::Canvas& c, int L, int flags) {
    for (int k = 0; k < L; ++k) {
        int x, y, dir;
        spot(ringOf(k << 8, L, flags), x, y, dir);
        c.fill(A::snap(x - 4), A::snap(y) - 1, 9, 3, 0xe8dcc0, 200);
    }
}

// The Mischief sheep in front of the car that braked for it: shadow, wool, its shade, head, legs.
constexpr Part kSheep[] = {
    {9, 9, 60, 33, 0, 90, 0, 1}, {3, 3, 45, 24, 1, 255, 6, 0}, {6, 3, 39, 21, 2, 255, 6, 0}, {9, 21, 33, 6, 3, 255, 0, 0},
    {48, 9, 15, 12, 4, 255, 3, 0}, {12, 27, 6, 9, 4, 255, 0, 0}, {36, 27, 6, 9, 4, 255, 0, 0},
};
constexpr uint32_t kSheepPal[] = {0x1a1a14, kCream, 0xf6f0e2, 0xd8ccb4, 0x2a2420};
void sheep(gfx::Canvas& c, int x, int y, int dir) { sprite(c, A::snap(x) - 33, A::snap(y) - 21, dir, kSheep, sizeof kSheep / sizeof kSheep[0], kSheepPal); }
}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect a) {
    const State& s = *static_cast<const State*>(in.st);
    (void)a;   // the scene is laid out on the full screen, as its backdrop is
    const int L = clampRoad(s.road), n = clampCars(s.n), flags = sensors(in.knobs[kSensors]);
    stitches(c, L, flags);
    sign(c, limit(in.knobs[kLimit]));
    for (int j = 0; j < flags; ++j) flag(c, poleOf(j, flags), s.wave[j] < cap::kTicksPerStep);
    // Cars hop a step at a time, like magnets moved on a board: the frame changes once a 16th, not every frame (L19).
    c.pushClip(kRx0 - 6, 0, kStraight + 12, gfx::kHeight);   // into the tunnel mouths
    for (int i = 0; i < n; ++i) {
        int x, y, dir;
        spot(ringOf((s.pos[i] % L) << 8, L, flags), x, y, dir);
        car(c, x, y, dir, kCarCol[i % kCarCols], stopped(s.vel[i]));
    }
    if (s.sheepAge < 4 && s.sheep < n) {
        int x, y, dir;
        spot(ringOf(((s.pos[s.sheep] % L) << 8) + 384, L, flags), x, y, dir);
        sheep(c, x + dir * 24, y, dir);
    }
    c.popClip();
}

}   // namespace traffic
}   // namespace worlds
