// Traffic's face: the ring road from above, with its flags, its cars and the sheep.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "gfx/Pets.h"
#include "worlds/Mine.h"
#include "worlds/Q15Sine.h"
#include "worlds/Traffic.h"

namespace worlds {
namespace traffic {

namespace {
namespace A = gfx::art;

int clampRoad(int L) { return L < kMinRoad ? kMinRoad : L > kMaxRoad ? kMaxRoad : L; }
int clampCars(int n) { return n < 0 ? 0 : n > kMaxCars ? kMaxCars : n; }
bool stopped(uint8_t v) { return (v & kSpeedMask) == 0 || (v & kBraked); }
}   // namespace

// The WORLD page's scene, over its backdrop. The ring road is two straights joined by tunnels. A line crosses it at
// each baked pole, in the colour of the lane its flag plays; the road between poles is stretched so that a car's nose
// is on the line on the tick it sounds. The model moves cars once a step; the face glides them, two files abreast so
// every car in a queue shows.
namespace {
constexpr int kTopY = 146, kBotY = 384, kRx0 = 96, kRx1 = 868;   // render.py TOP_Y, BOT_Y, RX0, RX1
constexpr int kStraight = kRx1 - kRx0, kRing = 2 * kStraight;   // the ring's length on screen
constexpr int kRoadHalf = 34;
// In the order a car meets them, as screen-ring positions
constexpr int kPoleS[kChannels] = {250 - kRx0, 640 - kRx0, kStraight + (kRx1 - 740), kStraight + (kRx1 - 420)};
constexpr uint32_t kCarCol[] = {0xd8604a, 0x4a7ab0, 0xe0b040, 0x5aa08a, 0xe08a3a,
                                0xece0c8, 0x8a5aaa, 0x6a8a4a, 0xc84a6a};
constexpr int kCarCols = sizeof(kCarCol) / sizeof(kCarCol[0]);
constexpr int kCarW = 42, kCarH = 27;
constexpr int kMouth = 54;   // the tunnel's arch at either end: no sheep there
constexpr int kAbreast = 14;   // from the stitches to each file
constexpr int kRangTicks = 14;   // ticks a line and its flag stay lit after a pass
constexpr int kWornTicks = 36;   // ticks the car does
constexpr int kGlow = 3;   // art px; it draws in to one before it ends
constexpr int kChimeArcs = 2;   // dotted arcs round a waving flag
// kNoLane: a flag no lane hears
constexpr uint32_t kCream = 0xf2e6ca, kInk = 0x1c1816, kGlass = 0x2a3040, kNoLane = 0x9a9484;

// The pole of flag j: spread over the four, in ring order
int poleOf(int j, int flags) { return j * kChannels / flags; }

// Screen-ring position (0..kRing) of road position p (Q8 cells): linear between the flags in use, so each flag's cell
// lands on its pole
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
    if (s < kStraight) {
        x = kRx0 + s;
        y = kTopY;
        dir = 1;
    } else {
        x = kRx1 - (s - kStraight);
        y = kBotY;
        dir = -1;
    }
}

// Out of line, so its calls share one copy (flash)
__attribute__((noinline)) void disc(gfx::Canvas& c, int x, int y, int r, uint32_t col, int alpha = 255) {
    A::disc(c, x, y, r, col, alpha);
}

// A sprite as a table of rects in screen px, drawn facing right and mirrored across its width facing left: a table walk
// takes less flash than a call per rect. still: not mirrored (the shadow falls down-right either way)
struct Part {
    int8_t x, y, w, h;
    uint8_t colour, alpha, radius, still;
};
void sprite(gfx::Canvas& c, int x0, int y0, int dir, int width, const Part* p, int n, const uint32_t* pal) {
    for (int i = 0; i < n; ++i) {
        const int x = dir > 0 || p[i].still ? p[i].x : width - p[i].x - p[i].w;
        c.fill(x0 + x, y0 + p[i].y, p[i].w, p[i].h, pal[p[i].colour], p[i].alpha, p[i].radius);
    }
}

enum CarInk : uint8_t { kShadowInk, kTyre, kDie, kBody, kLit, kShade, kGlassInk, kHead, kTail };
constexpr Part kCar[] = {
    {4, 6, 42, 24, kShadowInk, 100, 0, 1}, {6, 0, 9, kCarH, kTyre, 255, 0, 0},   {27, 0, 9, kCarH, kTyre, 255, 0, 0},
    {0, 3, kCarW, 21, kDie, 255, 3, 0},    {3, 6, 36, 15, kBody, 255, 0, 0},     {3, 6, 36, 3, kLit, 80, 0, 0},
    {3, 18, 36, 3, kShade, 70, 0, 0},      {27, 6, 6, 15, kGlassInk, 255, 0, 0}, {9, 6, 3, 15, kGlassInk, 255, 0, 0},
    {39, 6, 3, 3, kHead, 255, 0, 0},       {39, 18, 3, 3, kHead, 255, 0, 0},     {0, 6, 3, 4, kTail, 255, 0, 0},
    {0, 17, 3, 4, kTail, 255, 0, 0},
};
// Its nose at x, its middle at y, on the pixel and not the art pixel: a glide snapped to 3 px stutters. `rang`: the
// colour it lights in, or 0, `glow` px wide
void car(gfx::Canvas& c, int x, int y, int dir, uint32_t col, bool braking, uint32_t rang, int glow) {
    const int left = dir > 0 ? x - kCarW : x, top = y - kCarH / 2;
    if (rang) c.fill(left - glow, top + 3 - glow, kCarW + 2 * glow, kCarH - 6 + 2 * glow, rang, 255, glow);
    const uint32_t pal[] = {0x1a1a14, kInk,     rang ? 0xffffffu : kCream,      col, 0xffffff, 0x000000,
                            kGlass,   0xfff0c0, braking ? 0xff4030u : 0x7a2a22u};
    sprite(c, left, top, dir, kCarW, kCar, sizeof kCar / sizeof kCar[0], pal);
    if (braking) c.fill(dir > 0 ? left - 6 : left + kCarW, top + 6, 6, kCarH - 12, 0xff3020, 130);   // their glow
}

// The line at pole p, solid as a car crosses it and sounds
void line(gfx::Canvas& c, int p, uint32_t col, bool rang) {
    int x, y, dir;
    spot(kPoleS[p], x, y, dir);
    if (rang) c.fill(x - 3, y - kRoadHalf, 6, 2 * kRoadHalf, col);
    else
        for (int k = -kRoadHalf + 2; k < kRoadHalf - 6; k += 12) c.fill(x - 1, y + k, A::kPx, 2 * A::kPx, col, 210);
}

// The road at the selected lane's flag, fainter where SENSORS has hung none yet
void crossing(gfx::Canvas& c, int p, uint32_t col, bool hung) {
    constexpr int kWide = 27;
    int x, y, dir;
    spot(kPoleS[p], x, y, dir);
    c.fill(A::snap(x) - kWide / 2, y - kRoadHalf + 2, kWide, 2 * kRoadHalf - 4, col, hung ? 150 : 70);
}

// Flat at rest; rippled, with dotted chime arcs, after a car passes
void flag(gfx::Canvas& c, int p, uint32_t col, bool wave) {
    int x, y, dir;
    spot(kPoleS[p], x, y, dir);
    const int fy = dir > 0 ? A::snap(kTopY - kRoadHalf - 42) : A::snap(kBotY + kRoadHalf + 6), fx = A::snap(x) + 3;
    c.fill(fx + 3, fy + 3, 27, 12, 0x1a1a14, 70);
    if (wave) {
        static constexpr uint8_t kRow[] = {3, 6, 9, 8, 6};   // render.py's rippled rows, art px wide
        for (int r = 0; r < (int)sizeof kRow; ++r) c.fill(fx, fy + r * A::kPx, kRow[r] * A::kPx, A::kPx, col);
        c.fill(fx, fy, 9, 3, 0xffffff, 80);
        for (int k = 0; k < kChimeArcs; ++k) {
            const int rr = 15 + 9 * k;
            // cos, sin of -0.7..0.7 rad, Q3 of the radius: (cos ~ 1)
            static constexpr int8_t kArc[][2] = {{-7, -5}, {-4, -3}, {0, 0}, {4, 3}, {7, 5}};
            for (const auto& q : kArc)
                c.fill(A::snap(x + 30 + rr - (q[0] < 0 ? -q[0] : q[0]) / 3), A::snap(fy + 6 + rr * q[1] / 8), 3, 3,
                       kCream, 220 - 70 * k);
        }
    } else {
        c.fill(fx, fy, 27, 12, col);
        c.fill(fx, fy, 27, 3, 0xffffff, 80);
    }
}

// LIMIT: a chevron per cell a step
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

// ROAD: a stitch per cell
void stitches(gfx::Canvas& c, int L, int flags) {
    for (int k = 0; k < L; ++k) {
        int x, y, dir;
        spot(ringOf(k << 8, L, flags), x, y, dir);
        c.fill(A::snap(x - 4), A::snap(y) - 1, 9, 3, 0xe8dcc0, 200);
    }
}

constexpr int kSheepW = 39, kSheepH = 27;
constexpr Part kSheep[] = {
    {4, 9, 33, 21, 0, 90, 0, 1},  {0, 3, 30, 18, 1, 255, 6, 0}, {3, 3, 24, 15, 2, 255, 5, 0},
    {6, 15, 21, 6, 3, 255, 0, 0}, {27, 6, 12, 9, 4, 255, 3, 0}, {6, 21, 3, 6, 4, 255, 0, 0},
    {21, 21, 3, 6, 4, 255, 0, 0},
};
constexpr uint32_t kSheepPal[] = {0x1a1a14, kCream, 0xf6f0e2, 0xd8ccb4, 0x2a2420};
// It hops in from the far verge, stands, and hops off to the near one: `age` in ticks since it stepped out
void sheep(gfx::Canvas& c, int x, int y, int dir, int age) {
    constexpr int kVerge = kRoadHalf + 12, kIn = cap::kTicksPerStep / 2, kStay = cap::kTicksPerStep,
                  kEnd = (kSheepSteps - 1) * cap::kTicksPerStep;
    if (age >= kEnd) return;
    const bool still = age >= kIn && age < kStay;
    const int off = age < kIn ? kVerge * (kIn - age) / kIn : still ? 0 : -kVerge * (age - kStay) / (kEnd - kStay);
    const int hop = still ? 0 : 9 * wmath::sinQ15((uint32_t)(age % kIn) * (0x80000000u / kIn)) >> 15;
    sprite(c, x - kSheepW / 2, y - off - hop - kSheepH / 2, dir, kSheepW, kSheep, sizeof kSheep / sizeof kSheep[0],
           kSheepPal);
}

// They drift with the wind.
constexpr Part kGlints[] = {{3, 3, 36, 3, 0, 255, 0, 0},
                            {0, 0, 36, 3, 1, 255, 0, 0},
                            {54, 12, 24, 3, 0, 255, 0, 0},
                            {51, 9, 24, 3, 1, 255, 0, 0}};
// kGlints. There and back in about four seconds
void pond(gfx::Canvas& c, uint32_t ms) {
    sprite(c, 615 + (wmath::sinQ15(ms << 20) >> 12), 216, 1, 0, kGlints, 4, kSheepPal);
}

// Fern runs from end to end of the field, then sits.
void herd(gfx::Canvas& c, const gfx::Pets& p) {
    constexpr int kFrom = 573, kTo = 756, kGrassY = 345, kStride = 15;
    constexpr uint32_t kRunMs = 4200, kLapMs = 9000;
    const uint32_t lap = p.moves.runMs / kLapMs, ms = p.moves.runMs % kLapMs;
    const bool back = lap & 1, runs = ms > 0 && ms < kRunMs;
    const int t = runs ? (int)(ms * 256 / kRunMs)
        : ms           ? 256
                       : 0,
              gone = (kTo - kFrom) * (t * t * (768 - 2 * t) >> 16) / 256;
    const int x = back ? kTo - gone : kFrom + gone, flip = back ? gfx::Canvas::kMirror : 0;
    if (runs) p.draw(c, gfx::pets::kFernRuns, gone / kStride % 2, x, kGrassY, flip);
    else p.draw(c, gfx::pets::kFernFar, p.wags(), x, kGrassY, flip);
}

// Where car i's nose is, in Q8 cells, `u` ticks into the step: the model has moved the car already, so it is v (1 - u /
// step) cells short. The nose leads the car's cell by one, which is where a flag counts it.
int noseOf(const State& s, int i, int L, int u) {
    return ((s.pos[i] % L + 1) << 8) - (s.vel[i] & kSpeedMask) * 256 * (cap::kTicksPerStep - u) / cap::kTicksPerStep;
}

// The car that crossed flag j last (cars never overtake)
int lastPast(const State& s, int n, int L, int cell, int u) {
    constexpr int kOn = 64;   // a pass sounds on the tick before it is due: a nose this short of the line is on it
    int best = -1, bestPast = L << 8;
    for (int i = 0; i < n; ++i) {
        const int past = (noseOf(s, i, L, u) + kOn - (cell << 8) + (2 * L << 8)) % (L << 8);
        if (past < bestPast) {
            bestPast = past;
            best = i;
        }
    }
    return best;
}
}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect a) {
    State s = *static_cast<const State*>(in.st);
    for (uint8_t& age : s.wave) age = aged(age, in.rest);
    (void)a;   // the scene always fills the screen
    const int L = clampRoad(s.road), n = clampCars(s.n), flags = sensors(in.knobs[kSensors]);
    // the tick of the step the state is as of,
    const int on = (int)((s.t + cap::kTicksPerStep - 1) % cap::kTicksPerStep) + in.rest;
    // and after STOP every car rolls to the end of it
    const auto by = [](int tick) { return tick < cap::kTicksPerStep ? tick : cap::kTicksPerStep; };
    const int u = by(on);
    if (in.channel < kChannels)
        crossing(c, in.channel < flags ? poleOf(in.channel, flags) : in.channel, mineIn(in), in.channel < flags);
    stitches(c, L, flags);
    sign(c, limit(in.knobs[kLimit]));
    if (in.pets) {
        pond(c, in.pets->moves.runMs);
        herd(c, *in.pets);
    }
    uint32_t rang[kMaxCars] = {};
    uint8_t glows[kMaxCars] = {};
    for (int j = 0; j < flags; ++j) {
        const uint32_t col = in.lane[j] ? in.lane[j] : kNoLane;
        // Energy holds a pass back: the flag waves, no more
        const bool passed = in.lane[j] && s.wave[j] < kRangTicks, heard = in.lane[j] && in.lane[j] == in.part[j];
        const int glow =
            heard && s.wave[j] < kWornTicks ? A::kPx * (1 + kGlow * (kWornTicks - 1 - s.wave[j]) / kWornTicks) : 0;
        line(c, poleOf(j, flags), col, passed && heard);
        flag(c, poleOf(j, flags), col, passed);
        const int who = glow ? lastPast(s, n, L, flagCell(j, flags, L), u) : -1;
        // two flags in quick succession: the later one's
        if (who >= 0 && glow > glows[who]) {
            rang[who] = col;
            glows[who] = (uint8_t)glow;
        }
    }
    c.pushClip(kRx0 - 6, 0, kStraight + 12, gfx::kHeight);   // into the tunnel mouths
    for (int i = 0; i < n; ++i) {
        const int at = ringOf(noseOf(s, i, L, u), L, flags),
                  file = i == n - 1 && (n & 1) ? 0
            : i & 1                            ? kAbreast
                                               : -kAbreast;
        int x, y, dir;
        spot(at, x, y, dir);
        const int len = (at - ringOf(noseOf(s, i, L, by(on - A::kSmearTicks)), L, flags) + kRing) % kRing;
        A::smear(c, x - dir * (kCarW - 3), y + file, dir, len, 15, kCarCol[i % kCarCols]);   // LIMIT's speed, seen
        car(c, x, y + file, dir, kCarCol[i % kCarCols], stopped(s.vel[i]), rang[i], glows[i]);
        const int past = at % kStraight;   // its nose is out of one tunnel and its tail still going into the other
        if (past < kCarW + 12) {
            spot((at - past + kRing - 1) % kRing, x, y, dir);
            car(c, x + dir * (past + 1), y + file, dir, kCarCol[i % kCarCols], stopped(s.vel[i]), rang[i], glows[i]);
        }
    }
    if (s.sheepAge >= 1 && s.sheepAge < kSheepSteps) {
        int x, y, dir;
        spot(ringOf((s.sheepAt % L) << 8, L, flags), x, y, dir);
        if (x > kRx0 + kMouth && x < kRx1 - kMouth)
            sheep(c, x + dir * kSheepW / 2, y, dir, (s.sheepAge - 1) * cap::kTicksPerStep + on);
    }
    c.popClip();
}

}   // namespace traffic
}   // namespace worlds
