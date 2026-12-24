// Sandpile face: the pile seen from above, one block per cell, brighter the more grains it holds; a dammed
// cell (four or more, waiting for the release) is full and swells; the last grain's cell is ringed, and a wave
// throws dust (a ring round the square) for a 16th. The square is static between grains, so a frame changes one
// cell at a time while the pile loads and all of it only on a release: the cheap drawing design L19 asks for.
// The designed desert scene is the view stream's (U04); this face keeps the kernel's state legible.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "gfx/Pets.h"
#include "worlds/Mine.h"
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

// ---- the WORLD page's scene (U04): the visual package's desert at dusk (worlds/sandpile/render.py), over its backdrop. The pile is a field of cells
// in perspective under the gantry; a cell is a heap a step taller a grain, dark when low and golden at three, when one more topples it.
// Everything the sand does is drawn as the sand doing it:
//   the hopper slides to the next grain's cell, which is marked, and lets it go in time to land on its sound; the heap it joins lights;
//   a heap that topples slumps as it throws a grain to each neighbour, off the edge at the edge, and the neighbours grow as the grains arrive;
//   the sand an avalanche crosses lights wave by wave, brightest at its front, in the colour of the lane it started on, and goes out in the same order;
//   where a heap has gone, a shallow print of it is left: no cell is ever a plain box;
//   a dammed cell (HOLD) stands white-hot over the rest, where the release will start, and grains roll off the dam.
//   Mischief is the lizard's: it sleeps beside the field and leaps as a grain is thrown wide.
// HOLD's rope round the field sags as the dam loads and lies on the sand while it releases; the sun crosses the sky over the cycle.
namespace {
namespace A = gfx::art;
constexpr int kRows[kSide] = {268, 283, 303, 325, 349, 374, 400, 428};   // render.py ROWS and SPAN (Q4), field centre CX
constexpr int kSpan16[kSide] = {544, 649, 754, 859, 965, 1070, 1175, 1280};
constexpr int kDeep[kSide] = {12, 15, 18, 18, 21, 21, 24, 24};           // how far back a cell's ground reaches from its front edge, px
constexpr int kTerrace[kSide] = {6, 6, 6, 6, 9, 9, 9, 9};                // what a grain adds to a heap, px
constexpr int kCx = 440;
constexpr int kWidest = 72;          // the widest heap, screen columns
constexpr int kFull = 4;             // the tallest heap: a dammed cell
constexpr int kRopeCols = 200;       // longest rope span between posts, screen columns
constexpr int kLandTicks = 18;       // how long a landing lights its heap
constexpr int kFlyTicks = 18;        // how long a toppled grain is in the air, when the next wave leaves it that long
constexpr int kWakeTicks = 2 * cap::kTicksPerStep;    // how long the avalanche's path stays lit after its last wave; then it goes out,
constexpr int kDrainTicks = cap::kTicksPerStep;       // an age each of these, the oldest ground first
constexpr int kWakeAlpha[] = {0, 90, 170, 255};       // how much of the lane's colour its sand has, by its age on the path (0: not on it)
constexpr int kHopperY = 120;        // the hopper's mouth: it hangs clear of the page's name
constexpr uint32_t kEdge = 0x4a2630, kPad = 0x8a4a4c, kGrainC = 0xfff0b8, kMuteC = 0xc4bcc0;
constexpr uint32_t kBody[kFull] = {0x9a5038, 0xcc6c3a, 0xe8a844, 0xf6e2b0};   // a mound of one, two, three grains; dammed
constexpr uint32_t kTop[kFull] = {0xb8684a, 0xec9650, 0xffdc80, 0xffffff};

// The front middle of a cell, which may lie a step outside the field (where a lost grain goes).
int siteX(int r, int c) { const int q = r < 0 ? 0 : r >= kSide ? kSide - 1 : r; return kCx + ((2 * c - 7) * kSpan16[q]) / 32; }   // render.py site_xy
int siteY(int r) { return r < 0 ? kRows[0] - 12 : r >= kSide ? kRows[kSide - 1] + 24 : kRows[r]; }

bool bit(const uint8_t* rows, int r, int x, int n) { return r >= 0 && r < n && x >= 0 && x < n && (rows[r] >> x & 1); }

// A heap `h8` grains tall (Q8) on display cell (r, c): a cone of sand, a step taller a grain, lit on the sun's side, with an edge so neighbours stay
// apart; `lit` (0..255) of `light` in it.
void mound(gfx::Canvas& c, int r, int col, int h8, uint32_t light, int lit) {
    if (h8 <= 0) return;
    const int h = h8 > (kFull - 1) << 8 ? kFull : (h8 + 255) >> 8, tall = h8 * kTerrace[r] >> 8;
    const int half = A::snap(kSpan16[r] / 16 * 7 / 16), y = A::snap(siteY(r)), x0 = A::snap(siteX(r, col)) - half;
    int16_t ys[kWidest];
    const int n = 2 * half < kWidest ? 2 * half : kWidest;
    for (int i = 0; i < n; ++i) {
        const int d = i / A::kPx * A::kPx + 1 - half, d8 = (d < 0 ? -d : d) * 256 / half;   // Q8 of the way out from the middle, an art pixel at a time
        ys[i] = (int16_t)(y - A::snap(tall * (256 - (3 * d8 + (d8 * d8 >> 8)) / 4) >> 8) - A::kPx + 1);   // nearly straight sides, the top a little round
    }
    const uint32_t body = gfx::mix(light, kBody[h - 1], lit * 3 / 4), top = gfx::mix(0xffffff, gfx::mix(light, kTop[h - 1], lit), lit / 4);
    c.curve(x0, ys, n, A::kPx, kEdge, y, body, 255);
    c.fill(x0, y, n, A::kPx, kEdge);
    for (int i = 0; i < half; ++i) ys[i] = (int16_t)(ys[i] + 2);
    const int in = h > 1 ? 2 * A::kPx : A::kPx;
    c.curve(x0 + in, ys + in, half - in, 1, top, y - (h > 1 ? A::kPx : 0), top, 255);
}

// The print a heap leaves in the sand: an oval in art pixels, as wide as its cell. Under a heap its rim shows.
void print(gfx::Canvas& c, int r, int col, uint32_t colour, int alpha) {
    static constexpr int8_t kIn[] = {4, 1};   // how far in its first and last rows start, art px
    const int w = A::snap(kSpan16[r] / 16 - A::kPx), d = kDeep[r], x = A::snap(siteX(r, col)) - w / 2, y = siteY(r) - d + 6;
    const int ends = (int)sizeof kIn;
    for (int k = 0; k < ends; ++k) {
        const int in = kIn[k] * A::kPx;
        c.fill(x + in, y + k * A::kPx, w - 2 * in, A::kPx, colour, alpha);
        c.fill(x + in, y + d - (k + 1) * A::kPx, w - 2 * in, A::kPx, colour, alpha);
    }
    if (d > 2 * ends * A::kPx) c.fill(x, y + ends * A::kPx, w, d - 2 * ends * A::kPx, colour, alpha);
}

// A pennant on a pole at the front corner of a cell, `side` of its heap and clear of a grain's fall.
void pennant(gfx::Canvas& c, int r, int col, int side, uint32_t colour) {
    static constexpr uint8_t kCloth[] = {6, 5, 4, 2};   // its rows, art px wide
    const int x = A::snap(siteX(r, col) + side * kSpan16[r] / 36), foot = A::snap(siteY(r)), top = foot - kFull * kTerrace[r] - 9, rows = (int)sizeof kCloth;
    c.fill(x, top - A::kPx, A::kPx, foot - top + A::kPx, kEdge);
    for (int k = 0; k < rows; ++k) c.fill(x + A::kPx, top + (k - 1) * A::kPx, (kCloth[k] + 1) * A::kPx, 3 * A::kPx, kEdge);
    for (int k = 0; k < rows; ++k) c.fill(x + A::kPx, top + k * A::kPx, kCloth[k] * A::kPx, A::kPx, colour);
}

// A grain in the air: a clod of sand with a dark underside.
void clod(gfx::Canvas& c, int x, int y, int size, int alpha = 255, uint32_t col = kGrainC) {
    c.fill(x - size / 2, y - size / 2 + A::kPx, size, size, kEdge, alpha, A::kPx);
    c.fill(x - size / 2, y - size / 2, size, size, col, alpha, A::kPx);
}

// The sun: one day a cycle, up on the left and down on the right, faint at both ends, so the loop's end is a sunset and never a jump back.
void sun(gfx::Canvas& c, int cycle) {
    constexpr int kFrom = 200, kFar = 520, kLow = 196, kHigh = 62, kDawn = 65536 / 16;
    const int t = cycle >> 4, x = kFrom + (kFar * t >> 12), y = kLow - (int)(4LL * kHigh * t * (4096 - t) >> 24);
    const int edge = cycle < 32768 ? cycle : 65535 - cycle, lit = edge >= kDawn ? 255 : edge * 255 / kDawn;
    A::disc(c, x, y, 39, 0xf8c070, 46 * lit / 255, true);
    A::disc(c, x, y, 30, 0xfad890, 110 * lit / 255, true);
    A::disc(c, x, y, 21, 0xfff0c0, lit, true);
    c.fill(x - 6, y - 12, 6, 3, 0xffffff, lit);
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

// A pixel sprite from strings, one char an art pixel; each run of one colour in a row is one fill. (x, y): its top left, on whole pixels.
struct Ink { char ch; uint32_t c; };
template <int R, int I>
void sprite(gfx::Canvas& c, int x, int y, const char* const (&rows)[R], const Ink (&ink)[I]) {
    for (int r = 0; r < R; ++r)
        for (const char* s = rows[r], *p = s; *p;) {
            const char* e = p;
            while (*e == *p) ++e;
            for (const Ink& k : ink)
                if (k.ch == *p) c.fill(x + (int)(p - s) * A::kPx, y + r * A::kPx, (int)(e - p) * A::kPx, A::kPx, k.c);
            p = e;
        }
}

// The lizard on the sand beside the field: asleep, or `leap` (Q8) of the way through a leap with a "!" over it.
void lizard(gfx::Canvas& c, int leap) {
    static const char* const kFlat[] = {"..............kkkkk...", ".......kkkkkkkLLLLLk..", "kkkkkkkGGLLLLLGGGGkGk.", ".kDGDGDGGGGGGGGGGGGGGk", "..kkkDDDDDDDDDDDDDDkk.", "......kDk.....kDk....."};
    static const char* const kLeap[] = {"...............kkkkk..", "..............kLLLLLk.", "........kkkkkkGGGGeGk.", "kk....kkGLLLLLGGGGGGGk", ".kDk.kGGGGGGGGGGGGGkk.", "..kDGDGGGGGGGGGGGkk...", "...kkDDDDDDDDDDDk.....", "....kDk.....kDk.......", "...kDk.......kDk......"};
    static const Ink kSkin[] = {{'k', 0x1c1008}, {'G', 0x7aa04a}, {'L', 0xb4d070}, {'D', 0x4a6a30}, {'e', 0xfff0c0}};
    constexpr int kX = 828, kY = 345, kHigh = 42;
    c.fill(kX + 6, kY + 18, 54, 6, 0x3a1a18, 90);   // its shadow stays on the sand
    if (leap <= 0 || leap >= 256) { sprite(c, kX, kY, kFlat, kSkin); return; }
    const int up = 4 * kHigh * leap * (256 - leap) >> 16;
    sprite(c, kX, kY - 9 - up, kLeap, kSkin);
    c.fill(kX + 72, kY - 48 - up, 6, 18, kGrainC);
    c.fill(kX + 72, kY - 24 - up, 6, 6, kGrainC);
}

// The hopper on its trolley at x, and the grain it let go, `fall` (Q8) of the way down to y (0: none yet).
void hopper(gfx::Canvas& c, int x, int fall, int y, uint32_t sand) {
    c.fill(x - 12, 69, 24, 6, 0x2c1418);                    // trolley
    c.fill(x - 9, 72, 18, 3, 0xc8845a);
    c.fill(x - 1, 75, 3, 24, 0xe6c48e);                     // its rope
    c.fill(x - 12, 99, 24, 15, 0x2c1418);                   // the funnel: outline, then the wood lit on the left
    c.fill(x - 9, 99, 18, 12, 0x6a3826);
    c.fill(x - 9, 99, 3, 12, 0xc8845a);
    c.fill(x - 6, 114, 12, 6, 0x2c1418);
    if (fall <= 0) { c.fill(x - 9, 96, 18, 3, sand); if (sand != kGrainC) c.fill(x - 9, 99, 18, 12, sand); return; }   // heaped, waiting
    const int at = kHopperY + (int)((int64_t)(y - kHopperY) * fall * fall >> 16);   // it gathers speed
    const int tail = at - kHopperY < 48 ? at - kHopperY : 48;
    c.fill(x - 1, at - tail, 3, tail, sand, 130);
    clod(c, x, at, 12, 255, sand);
}
}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect a) {
    const State& s = *static_cast<const State*>(in.st);
    (void)a;   // the scene is laid out on the full screen, as its backdrop is
    const int n = s.n < 1 ? 1 : s.n > kSide ? kSide : s.n;   // a copy: clamp what we index with
    const int lo = (kSide - n) / 2, u = (int)((s.sub + cap::kTicksPerStep) % cap::kTicksPerStep);
    const auto cellR = [&](uint8_t cell) { const int r = cell / kSide; return lo + (r < n ? r : n / 2); };
    const auto cellC = [&](uint8_t cell) { const int x = cell % kSide; return lo + (x < n ? x : n / 2); };
    sun(c, in.cycle);
    if (holdBars(in.knobs[kHold]) > 0) rope(c, (s.load > 48 ? 48 : s.load) * 256 / 48, s.hitsLeft > 0);

    // the ground: a print where a cell is empty, lit where the avalanche has been, and one where the next grain will land
    int own = s.began >= kSlip && s.began <= kSlump ? s.began : (int)kSlip;
    for (int ch = kSlip; ch <= kSlump && !in.part[own]; ++ch) own = in.part[ch] ? ch : own;   // nobody plays the band it started in: a band somebody does
    const uint32_t slide = in.part[own];   // 0: no lane plays any, and its path stays dark
    const int drained = s.dust < kWakeTicks ? 0 : 1 + (s.dust - kWakeTicks) / kDrainTicks;
    const auto ageOf = [&](int r, int x) { const int age = bit(s.wakeLo, r, x, n) + 2 * bit(s.wakeHi, r, x, n) - drained; return age > 0 ? age : 0; };
    for (int r = 0; r < n; ++r)
        for (int x = 0; x < n; ++x) {
            const int age = ageOf(r, x);
            if (!cellAt(s, r, x)) print(c, lo + r, lo + x, age && slide ? slide : kPad, age && slide ? 60 * age : 46);
        }
    const uint8_t next = s.aim != kNoAim ? s.aim : s.lastDrop;   // the cell the next grain is for: a print, or the lane's pennant if it plays the grains
    if (in.channel != kGrain && s.aim != kNoAim) print(c, cellR(next), cellC(next), kGrainC, 150);

    // the mounds: a cell a grain is flying to has not got it yet
    const int air = s.hitsLeft && s.gap < kFlyTicks && s.gap ? s.gap : kFlyTicks;
    const bool flying = s.dust < air;
    for (int r = 0; r < n; ++r)
        for (int x = 0; x < n; ++x) {
            int v = cellAt(s, r, x);
            if (flying) v -= bit(s.fell, r - 1, x, n) + bit(s.fell, r + 1, x, n) + bit(s.fell, r, x - 1, n) + bit(s.fell, r, x + 1, n);
            int h8 = (v < kFull ? v : kFull) << 8, lit = slide ? kWakeAlpha[ageOf(r, x)] : 0;
            uint32_t light = slide;
            if (flying && bit(s.fell, r, x, n)) h8 += ((kFull << 8) - h8) * (air - s.dust) / (air + 1);   // it slumps while its grains fly
            if (s.dropAge < kLandTicks && r * kSide + x == s.lastDrop && v) {   // a landing lights its heap, which springs up and settles
                const int left = kLandTicks - s.dropAge;
                light = gfx::mix(0xffffff, in.lane[kGrain], 160);
                lit = in.lane[kGrain] ? 255 * left / kLandTicks : 0;
                h8 += 160 * left * left / (kLandTicks * kLandTicks);
            }
            mound(c, lo + r, lo + x, h8, light, lit);
        }
    const int now = s.toppled <= 4 ? kSlip : s.toppled <= 16 ? kSlide : kSlump;
    const uint32_t thrown = in.lane[now] && in.lane[now] == in.part[now] ? kGrainC : kMuteC;   // a wave nobody hears throws grey grains
    if (flying)
        for (int r = 0; r < n; ++r)
            for (int x = 0; x < n; ++x) {
                if (!bit(s.fell, r, x, n)) continue;
                static constexpr int8_t kWay[][2] = {{-1, 0}, {0, -1}, {0, 1}, {1, 0}};
                const int x0 = siteX(lo + r, lo + x), y0 = siteY(lo + r) - 2 * kTerrace[lo + r], t = (s.dust + 1) * 256 / (air + 1);
                for (const auto& w : kWay) {
                    const int tr = lo + r + w[0], tc = lo + x + w[1];
                    const bool lost = r + w[0] < 0 || r + w[0] >= n || x + w[1] < 0 || x + w[1] >= n;
                    const int x1 = siteX(tr, tc), y1 = siteY(tr) - (lost ? 0 : kTerrace[lo + r]);
                    const int up = 2 * kTerrace[lo + r] * t * (256 - t) >> 14;   // half way, two steps of sand high
                    clod(c, x0 + (x1 - x0) * t / 256, y0 + (y1 - y0) * t / 256 - up, kTerrace[lo + r] + A::kPx, lost ? 255 - t * 3 / 4 : 255, thrown);
                }
            }

    // pennants in the lane's colour where it listens: by the heap the next grain is for, or at the corners of what an avalanche has to cover for it,
    // a slip four cells, a slide sixteen, a slump more
    if (in.channel == kGrain) {
        pennant(c, cellR(next), cellC(next), 1, mineIn(in));
    } else if (in.channel <= kSlump) {
        const int wide = in.channel == kSlump ? n : 2 << (in.channel - kSlip), from = (n - wide) / 2, to = from + wide - 1;
        for (int side = -1; side <= 1; side += 2) {
            const int x = lo + (side < 0 ? from : to);
            pennant(c, lo + from, x, side, mineIn(in));
            pennant(c, lo + to, x, side, mineIn(in));
        }
    }

    // the hopper: on its way to the next site, then letting the grain go
    const int from = siteX(cellR(s.lastDrop), cellC(s.lastDrop));
    const uint32_t sand = in.channel == kGrain ? mineIn(in) : kGrainC;
    if (s.aim == kNoAim) {
        hopper(c, from, 0, 0, sand);
    } else {
        constexpr int kSlideTicks = cap::kTicksPerStep / 2;
        const int r = cellR(s.aim), to = siteX(r, cellC(s.aim));
        const int go = s.aimAge || u >= kSlideTicks ? 256 : u * 256 / kSlideTicks, soft = go * go * (768 - 2 * go) >> 16;   // eased both ends
        const int start = s.aimAge ? 0 : kSlideTicks;
        const int fall = s.aimIn == 1 && u > start ? (u - start) * 256 / (cap::kTicksPerStep - start) : 0;
        hopper(c, from + (to - from) * soft / 256, fall, siteY(r) - kTerrace[r], sand);
    }
    if (s.rolled && s.dropAge < kFlyTicks) {   // off the dam: it bounces away
        const int r = cellR(s.lastDrop), t = s.dropAge;
        clod(c, from + 4 * t, siteY(r) - kTerrace[r] - t * (kFlyTicks - t), 9, 255 - 16 * t);
    }
    if (in.pets) in.pets->draw(c, gfx::pets::kTinySuns, in.pets->wags(), 84, 285);   // Tiny asleep in the shade of the near rock
    constexpr int kLeapTicks = 36;
    lizard(c, s.flung < kLeapTicks ? (s.flung + 1) * 256 / (kLeapTicks + 1) : 0);
}

}   // namespace sandpile
}   // namespace worlds
