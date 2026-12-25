// Fireflies face: the swarm as dots on a ring, each at its phase (top = flashing), lit for a beat's
// worth of ticks after it flashes. N small fills a frame: the cheap drawing the audit asks for.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "gfx/Pets.h"
#include "worlds/Fireflies.h"
#include "worlds/Mine.h"
#include "worlds/Q15Sine.h"

namespace worlds {
namespace fireflies {

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    const int n = s.n > cap::kWorldChannels ? cap::kWorldChannels : s.n;   // a copy: clamp what we index with
    const int cx = a.x + a.w / 2, cy = a.y + a.h / 2;
    const int rad = (a.w < a.h ? a.w : a.h) / 2 - 12;
    if (rad <= 0) return;
    c.stroke(cx - rad, cy - rad, 2 * rad, 2 * rad, 1, accent, true, 96, rad);
    for (int i = 0; i < n; ++i) {
        const uint32_t ph = s.phase[i] - 0x40000000u;   // a flash at the top
        const int x = cx + (int)((int64_t)wmath::cosQ15(ph) * rad >> 15), y = cy + (int)((int64_t)wmath::sinQ15(ph) * rad >> 15);
        const int lit = s.lastFlash[i] < kTicksPerBeat ? 255 - s.lastFlash[i] * 2 : 64;
        const int d = s.lastFlash[i] < kTicksPerBeat / 4 ? 14 : 10;
        c.fill(x - d / 2, y - d / 2, d, d, accent, lit, d / 2);
    }
}

// ---- the WORLD page's scene (U04): the visual package's pixel night (worlds/fireflies/render.py), over its backdrop. One cluster of lights a
// channel, at a home of its own in the meadow; its glow swells as the firefly nears its flash, and on it the cluster bursts into '+' sparkles in the colour of
// the lane that plays it, dying down as the light does, and the nearest pond catches it.
// COUNT flies them in from the trees at the meadow's edges, one by one, and out again. COUPLING draws dotted threads (bright while TENSION is high), the moon's phase is the cycle, and the lane's
// channel is ringed. Swell and moon are stepped (a few levels), so a frame changes only the clusters that moved a step: L19's few marks.
namespace {
namespace A = gfx::art;
struct Pond { int16_t x, y, rx, ry; };
constexpr Pond kPonds[] = {{170, 384, 100, 24}, {420, 420, 76, 16}, {612, 360, 62, 13}, {800, 404, 112, 26}, {335, 350, 28, 10}};
constexpr int16_t kHome[cap::kWorldChannels][2] = {{120, 300}, {213, 339}, {384, 318}, {330, 399}, {489, 378}, {606, 327}, {681, 372}, {834, 339}};
constexpr int kLightsPer = 6;   // lights in a cluster
constexpr int8_t kLights[cap::kWorldChannels][kLightsPer][2] = {   // each cluster's six lights (render.py: rng(100 + i), snapped to the art pixel)
    {{6, 6}, {-9, 3}, {-9, -3}, {0, -9}, {3, 9}, {12, 3}},    {{-6, 9}, {6, -3}, {-9, 6}, {-3, 3}, {3, -3}, {-3, 9}},
    {{0, -6}, {0, 3}, {-6, 6}, {-6, -3}, {-9, 3}, {3, 0}},    {{0, -3}, {-12, -6}, {6, -6}, {0, 6}, {0, 6}, {-3, -9}},
    {{6, 6}, {-3, 3}, {-6, -6}, {-9, -6}, {3, -3}, {-9, 6}},  {{-6, 3}, {12, 9}, {6, -9}, {3, 0}, {0, -3}, {-6, -6}},
    {{0, 9}, {-3, -9}, {-6, -6}, {6, 0}, {-9, 9}, {-6, -6}},  {{-9, 3}, {9, 0}, {9, 0}, {-6, 3}, {0, 0}, {-3, -9}},
};
constexpr uint8_t kPairs[][2] = {{0, 1}, {1, 2}, {2, 4}, {3, 4}, {4, 5}, {5, 6}, {6, 7}, {2, 3}};   // the threads COUPLING draws
constexpr uint32_t kMid = 0xe8d838, kCore = 0xfff07a, kDot = 0xfffbe0, kDim = 0x6a6a38, kWarm = 0xe8d870;
constexpr int kSwellSteps = 8;       // glow sizes between flashes (each is a frame that redraws the cluster)
constexpr int kMoonSteps = 16;       // moon phases over a cycle
constexpr int kMoonX = 717, kMoonY = 123, kMoonR = 36;
constexpr Tick kFlashTicks = kTicksPerBeat / 2;   // how long a flash shows
constexpr int kFlashSteps = 4;                   // and the steps it dies down in

int absi(int v) { return v < 0 ? -v : v; }

// The cluster's glow: two stepped pixel discs (no wide halo: its hard rim read as a bubble, and on a flash it doubled the tiles), then its six lights (a flash puts a '+' on four of them). swell 0..kSwellSteps-1; `flash`: kFlashSteps as it bursts, down to 1, 0 between flashes, in `lane`'s colour (0: no lane plays it).
void cluster(gfx::Canvas& c, int i, int x, int y, int swell, int flash, uint32_t lane) {
    const int top = kSwellSteps - 1;
    const int g = flash ? 9 + A::kPx * flash : 9 + A::snap(7 * swell / top);
    const int k = flash ? 256 - 40 * (kFlashSteps - flash) : 115 + 141 * swell / top;   // 0.45 + 0.55 swell, Q8
    const uint32_t heart = flash && lane ? lane : kCore, glint = flash && lane ? lane : kMid;
    // a small warm heart and a scatter of faint glints round it (a whole disc of glow read as a bubble): points of light, as fireflies are
    A::disc(c, x, y, flash ? 9 + A::kPx * (flash == kFlashSteps) : 6, heart, (flash ? 240 : 110) * k >> 8, true);
    static constexpr int8_t kGlint[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};   // count-ok: eight compass points
    const int gr = A::snap(g + 3), gd = A::snap((g + 3) * 7 / 10);
    for (int j = flash ? 0 : (i + swell / 2) & 1; j < 8; j += flash ? 1 : 2) {   // count-ok: every other compass point, alternating as the glow swells; all on a flash
        const int gx = kGlint[j][0] * (kGlint[j][1] ? gd : gr), gy = kGlint[j][1] * (kGlint[j][0] ? gd : gr);
        c.fill(x + gx, y + gy, A::kPx, A::kPx, glint, (flash ? 240 : 90) * k >> 8);
    }
    for (int j = 0; j < kLightsPer; ++j) {
        const int dx = kLights[i][j][0], dy = kLights[i][j][1];
        if (flash > 1 && j < 4) {
            c.fill(x + dx - 3, y + dy, 9, 3, lane ? lane : kDot, 220);
            c.fill(x + dx, y + dy - 3, 3, 9, lane ? lane : kDot, 220);
            c.fill(x + dx, y + dy, 3, 3, kDot);
        } else {
            const bool on = swell * 20 > 3 * top * (j + 1);   // swell > 0.15 (j + 1)
            c.fill(x + dx, y + dy, 3, 3, on ? (swell == top ? kDot : kWarm) : kDim);
        }
    }
}

// Where firefly i is: at home, or on its way between there and the nearer edge's trees, on a wandering arc that slows as it lands.
void whereIs(const State& s, int i, int& x, int& y) {
    x = kHome[i][0]; y = kHome[i][1];
    const int here = s.here[i] < kArrive ? s.here[i] : kArrive, away = (kArrive - here) * 256 / kArrive;   // 256 gone .. 0 home
    if (!away) return;
    const int go = away * away >> 8, from = x < gfx::kWidth / 2 ? -30 : gfx::kWidth + 30;
    x += (from - x) * go / 256;
    y += -60 * go / 256 + (int)(wmath::sinQ15((uint32_t)away << 25) * 18 >> 15);
}

// The nearest pond catches a cluster's light: staggered dashes under it, warm or the lane's. strength Q8.
void reflect(gfx::Canvas& c, int x, int y, int strength, uint32_t lane) {
    int best = 0;
    int32_t bestD = absi(kPonds[0].x - x) * 60 + absi(kPonds[0].y - y) * kPonds[0].rx;
    for (int p = 1; p < (int)(sizeof(kPonds) / sizeof(kPonds[0])); ++p) {
        const int32_t d = absi(kPonds[p].x - x) * 60 + absi(kPonds[p].y - y) * kPonds[p].rx;   // |dx| / rx + |dy| / 60, over rx * 60
        if ((int64_t)d * kPonds[best].rx < (int64_t)bestD * kPonds[p].rx) { best = p; bestD = d; }   // compared over rx_p * rx_best (64-bit)
    }
    const Pond& p = kPonds[best];
    if (absi(x - p.x) > p.rx + 30) return;
    const int lo = p.x - p.rx + 24, hi = p.x + p.rx - 24;
    const int rx = x < lo ? lo : x > hi ? hi : x;
    static constexpr int8_t kBig[][2] = {{36, 0}, {24, -3}, {30, 3}, {15, 0}, {9, 3}}, kSmall[][2] = {{27, 0}, {15, -3}, {9, 3}};
    const bool big = p.ry > 15;
    const int rows = big ? 5 : 3, top = p.y - p.ry + 9;
    for (int k = 0; k < rows; ++k) {
        const int w = big ? kBig[k][0] : kSmall[k][0], dx = big ? kBig[k][1] : kSmall[k][1];
        c.fill(A::snap(rx - w / 2 + dx), A::snap(top) + k * 6, w, 3, lane ? lane : k < 2 ? kCore : kMid, (210 - 30 * k) * strength >> 8);
    }
}

// What stands by a flash catches it: the painting's reeds and strands round (x, y), again in warmer colours, fading with it.
gfx::Backdrop gLit[cap::kWorldChannels];   // (each is drawn after this has returned)
void catchLight(gfx::Canvas& c, const gfx::Backdrop& still, int i, int x, int y, int flash, uint32_t light) {
    constexpr int kOut = 14, kAcross = 2 * kOut + 1;   // art px
    const int ax = x / A::kPx - kOut, ay = y / A::kPx - kOut;
    static constexpr struct { uint8_t at; uint32_t c; } kInk[] = {{0, 0x080810}, {9, 0x3a593a}, {12, 0x7b9a5a}};   // the painting's own: strands and edges, reeds in the dark, reeds
    gfx::Backdrop& b = gLit[i];
    b = still;
    for (const auto& k : kInk) b.pal[k.at] = gfx::rgb565(gfx::mix(light, k.c, 40 * flash));
    b.hash ^= (uint32_t)(i * kFlashSteps + flash) * 0x01000193u ^ light;
    c.picture(ax * A::kPx, ay * A::kPx, kAcross, kAcross, b, ax, ay, A::kPx);
}

// The moon: its phase is the cycle's place (new at CYCLE, full at the turn), a lit side over a dark disc, a pixel moon on the backdrop's halo.
void moon(gfx::Canvas& c, uint16_t cycle) {
    constexpr int R = kMoonR / A::kPx;   // 12 art px
    const uint32_t ph = (uint32_t)(cycle * kMoonSteps >> 16) * (0x100000000ull / kMoonSteps);   // the phase, stepped, as a turn
    const int32_t cq = wmath::cosQ15(ph);
    for (int ay = 0; ay < 2 * R; ++ay) {
        const int v = 2 * ay + 1 - 2 * R, y = kMoonY - kMoonR + ay * A::kPx;   // half art px from the centre
        const int limb = (int)wmath::isqrt64((uint64_t)(4 * R * R - v * v)), half = (limb + 1) / 2;
        const int lit = half - (((limb * cq >> 15) + 1) >> 1);   // art px from the terminator to the limb it lights
        c.fill(kMoonX - half * A::kPx, y, 2 * half * A::kPx, A::kPx, 0x485678);
        c.fill(kMoonX + (ph <= 0x80000000u ? half - lit : -half) * A::kPx, y, lit * A::kPx, A::kPx, 0xf2ecd2);   // waxing on the right, waning on the left
    }
}
}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect a) {
    const State& s = *static_cast<const State*>(in.st);
    const int n = s.n > cap::kWorldChannels ? cap::kWorldChannels : s.n;   // a copy: clamp what we index with
    const int awake = in.rest < kRestTicks ? kRestTicks - in.rest : 0;   // after STOP the last flash dies down, and the glows with it
    (void)a;   // the scene is laid out on the full screen, as its backdrop is
    moon(c, in.cycle);
    for (int k = 0; k < 2 * n; ++k) {   // what the flashes light first, then the flies over it
        const int i = k % n;
        int x, y;
        whereIs(s, i, x, y);
        const int since = s.lastFlash[i] + in.rest, flash = since < (int)kFlashTicks ? kFlashSteps - since * kFlashSteps / (int)kFlashTicks : 0;
        if (k < n) {
            if (flash && i % 7 && in.still) catchLight(c, *in.still, i, x, y, flash, in.lane[i] ? in.lane[i] : kMid);   // (the first and the last hang by the tall pines, which stay dark)
            continue;
        }
        const int swell = ((int)(s.phase[i] >> 24) * kSwellSteps >> 8) * awake / kRestTicks;
        cluster(c, i, x, y, swell, flash, in.lane[i]);
        if (flash) reflect(c, x, y, 256 * flash / kFlashSteps, in.lane[i]);
        else if (swell * 4 >= 3 * kSwellSteps) reflect(c, x, y, 64, 0);
    }
    if (in.knobs[kCoupling] > 20) {   // the threads: bright while the swarm is pulling together
        const uint32_t col = in.readings[0] >= 0x8000 ? 0xf0e078 : 0x8a8a48;
        for (const auto& p : kPairs)
            if (p[0] < n && p[1] < n) A::dots(c, kHome[p[0]][0], kHome[p[0]][1], kHome[p[1]][0], kHome[p[1]][1], 12, col);
    }
    if (in.pets) in.pets->draw(c, gfx::pets::kFernLies, in.pets->moves.slow.ms < 1600, 513, 429, 0, 205);   // Fern on the bank: she looks up at them now and then
    for (int i = n; i < cap::kWorldChannels; ++i) {   // leaving: a dim light on its way out
        if (!s.here[i]) continue;
        int x, y;
        whereIs(s, i, x, y);
        cluster(c, i, x, y, 0, 0, 0);
    }
    if (in.channel < cap::kWorldChannels) {   // the lane's own cluster, or the place one it waits for would have: a dotted ring in the lane's colour (a filled disc read as a bubble)
        int x, y;
        whereIs(s, in.channel, x, y);
        if (in.channel >= n) { x = kHome[in.channel][0]; y = kHome[in.channel][1]; }
        static constexpr int8_t kRing[16][2] = {{42, 0}, {39, 16}, {30, 30}, {16, 39}, {0, 42}, {-16, 39}, {-30, 30}, {-39, 16}, {-42, 0}, {-39, -16}, {-30, -30}, {-16, -39}, {0, -42}, {16, -39}, {30, -30}, {39, -16}};
        for (const auto& d : kRing) c.fill(A::snap(x + d[0]) - A::kPx, A::snap(y + d[1]), 3 * A::kPx, 2 * A::kPx, mineIn(in), 230);
    }
}

}   // namespace fireflies
}   // namespace worlds
