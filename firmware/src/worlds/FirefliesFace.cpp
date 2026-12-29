#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "gfx/Pets.h"
#include "worlds/Fireflies.h"
#include "worlds/Mine.h"
#include "worlds/Q15Sine.h"

namespace worlds {
namespace fireflies {

// Fireflies' face, over its backdrop. A cluster of lights a channel swells toward its flash, then bursts in the colour
// of the lane that plays it. Swell and moon move in a few steps, so a frame redraws little.
namespace {
namespace A = gfx::art;
struct Pond {
    int16_t x, y, rx, ry;
};
constexpr Pond kPonds[] = {
    {170, 384, 100, 24}, {420, 420, 76, 16}, {612, 360, 62, 13}, {800, 404, 112, 26}, {335, 350, 28, 10}};
constexpr int16_t kHome[cap::kWorldChannels][2] = {{120, 300}, {213, 339}, {384, 318}, {330, 399},
                                                   {489, 378}, {606, 327}, {681, 372}, {834, 339}};
constexpr int kLightsPer = 6;
constexpr int8_t kLights[cap::kWorldChannels][kLightsPer][2] = {
    // snapped to the art pixel
    {{6, 6}, {-9, 3}, {-9, -3}, {0, -9}, {3, 9}, {12, 3}},   {{-6, 9}, {6, -3}, {-9, 6}, {-3, 3}, {3, -3}, {-3, 9}},
    {{0, -6}, {0, 3}, {-6, 6}, {-6, -3}, {-9, 3}, {3, 0}},   {{0, -3}, {-12, -6}, {6, -6}, {0, 6}, {0, 6}, {-3, -9}},
    {{6, 6}, {-3, 3}, {-6, -6}, {-9, -6}, {3, -3}, {-9, 6}}, {{-6, 3}, {12, 9}, {6, -9}, {3, 0}, {0, -3}, {-6, -6}},
    {{0, 9}, {-3, -9}, {-6, -6}, {6, 0}, {-9, 9}, {-6, -6}}, {{-9, 3}, {9, 0}, {9, 0}, {-6, 3}, {0, 0}, {-3, -9}},
};
// the threads COUPLING draws
constexpr uint8_t kPairs[][2] = {{0, 1}, {1, 2}, {2, 4}, {3, 4}, {4, 5}, {5, 6}, {6, 7}, {2, 3}};
constexpr uint32_t kMid = 0xe8d838, kCore = 0xfff07a, kDot = 0xfffbe0, kDim = 0x6a6a38, kWarm = 0xe8d870;
constexpr int kSwellSteps = 8;   // each redraws the cluster
constexpr int kMoonSteps = 16;   // over a cycle
constexpr int kMoonX = 717, kMoonY = 123, kMoonR = 36;
constexpr Tick kFlashTicks = kTicksPerBeat / 2;
constexpr int kFlashSteps = 4;

int absi(int v) { return v < 0 ? -v : v; }

// swell: 0..kSwellSteps-1; flash: kFlashSteps as it bursts, down to 1, 0 between flashes; lane: its colour (0: no lane
// plays it)
void cluster(gfx::Canvas& c, int i, int x, int y, int swell, int flash, uint32_t lane) {
    const int top = kSwellSteps - 1;
    const int g = flash ? 9 + A::kPx * flash : 9 + A::snap(7 * swell / top);
    const int k = flash ? 256 - 40 * (kFlashSteps - flash) : 115 + 141 * swell / top;   // Q8
    const uint32_t heart = flash && lane ? lane : kCore, glint = flash && lane ? lane : kMid;
    // A small heart and faint glints: a whole disc of glow reads as a bubble.
    A::disc(c, x, y, flash ? 9 + A::kPx * (flash == kFlashSteps) : 6, heart, (flash ? 240 : 110) * k >> 8, true);
    static constexpr int8_t kGlint[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};
    const int gr = A::snap(g + 3), gd = A::snap((g + 3) * 7 / 10);
    // every other point, alternating as the glow swells; all on a flash
    for (int j = flash ? 0 : (i + swell / 2) & 1; j < 8; j += flash ? 1 : 2) {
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
            const bool on = swell * 20 > 3 * top * (j + 1);
            c.fill(x + dx, y + dy, 3, 3, on ? (swell == top ? kDot : kWarm) : kDim);
        }
    }
}

// At home, or on an arc between there and the nearer edge's trees
void whereIs(const State& s, int i, int& x, int& y) {
    x = kHome[i][0];
    y = kHome[i][1];
    // Q8: 256 gone
    const int here = s.here[i] < kArrive ? s.here[i] : kArrive, away = (kArrive - here) * 256 / kArrive;
    if (!away) return;
    const int go = away * away >> 8, from = x < gfx::kWidth / 2 ? -30 : gfx::kWidth + 30;
    x += (from - x) * go / 256;
    y += -60 * go / 256 + (int)(wmath::sinQ15((uint32_t)away << 25) * 18 >> 15);
}

// `lane`: the light's colour, 0: warm. `strength`: Q8
void reflect(gfx::Canvas& c, int x, int y, int strength, uint32_t lane) {
    int best = 0;
    int32_t bestD = absi(kPonds[0].x - x) * 60 + absi(kPonds[0].y - y) * kPonds[0].rx;
    for (int p = 1; p < (int)(sizeof(kPonds) / sizeof(kPonds[0])); ++p) {
        // |dx| / rx + |dy| / 60, over rx * 60
        const int32_t d = absi(kPonds[p].x - x) * 60 + absi(kPonds[p].y - y) * kPonds[p].rx;
        if ((int64_t)d * kPonds[best].rx < (int64_t)bestD * kPonds[p].rx) {
            best = p;
            bestD = d;
        }
    }
    const Pond& p = kPonds[best];
    if (absi(x - p.x) > p.rx + 30) return;
    const int lo = p.x - p.rx + 24, hi = p.x + p.rx - 24;
    const int rx = x < lo ? lo : x > hi ? hi : x;
    static constexpr int8_t kBig[][2] = {{36, 0}, {24, -3}, {30, 3}, {15, 0}, {9, 3}},
                            kSmall[][2] = {{27, 0}, {15, -3}, {9, 3}};
    const bool big = p.ry > 15;
    const int rows = big ? 5 : 3, top = p.y - p.ry + 9;
    for (int k = 0; k < rows; ++k) {
        const int w = big ? kBig[k][0] : kSmall[k][0], dx = big ? kBig[k][1] : kSmall[k][1];
        c.fill(A::snap(rx - w / 2 + dx), A::snap(top) + k * 6, w, 3,
               lane        ? lane
                   : k < 2 ? kCore
                           : kMid,
               (210 - 30 * k) * strength >> 8);
    }
}

// The painting's reeds in tiles a glow already draws: a flash lights them.
constexpr struct {
    uint8_t fly, x, y, h;
} kReeds[] = {   // art px
    {1, 71, 107, 5}, {1, 67, 107, 10}, {1, 69, 112, 5}, {3, 114, 135, 4}, {4, 162, 133, 4}, {4, 167, 130, 3}};

// Fern and the beaver, off the sheet (tools/art/fireflies.py): one small act at a time, by turns. The
// cluster over the beaver lights its edge.
constexpr gfx::Figure kFern{6, 0, 40, 22}, kBeaver{132, 0, 21, 13};
constexpr int kByBeaver = 1;   // a cluster
constexpr uint32_t kMoonlit = 0x7886a8;
void company(gfx::Canvas& c, const gfx::Pets& pets, const gfx::Backdrop& sheet, uint32_t onBeaver) {
    const auto draw = [&](const gfx::Figure& f, int frame, int x, int foot, uint32_t edge) {
        c.figure(x * A::kPx, (foot - f.h) * A::kPx, f.w, f.h, sheet, f.x + frame * (f.w + gfx::Pets::kGap), f.y, edge,
                 0);
    };
    const uint32_t fern = pets.turn(0, 2), beaver = pets.turn(1, 2);
    // up, and two wags
    draw(kFern, fern >= 2000 ? 0 : 1 + (fern >= 500 && fern / 250 % 2 == 0), 177, 144, kMoonlit);
    // sits, leans, pushes the stick home twice; then the tail, up and down
    static constexpr uint8_t kWork[] = {1, 2, 2, 1, 2, 2, 1, 0, 3, 0};
    constexpr uint32_t kPoseMs = 180;
    draw(kBeaver, beaver < sizeof kWork * kPoseMs ? kWork[beaver / kPoseMs] : 0, 64, 133, onBeaver);
}

// new at CYCLE's start, full half way
void moon(gfx::Canvas& c, uint16_t cycle) {
    constexpr int R = kMoonR / A::kPx;
    const uint32_t ph = (uint32_t)(cycle * kMoonSteps >> 16) * (0x100000000ull / kMoonSteps);   // stepped, as a turn
    const int32_t cq = wmath::cosQ15(ph);
    for (int ay = 0; ay < 2 * R; ++ay) {
        const int v = 2 * ay + 1 - 2 * R, y = kMoonY - kMoonR + ay * A::kPx;   // half art px from the centre
        const int limb = (int)wmath::isqrt64((uint64_t)(4 * R * R - v * v)), half = (limb + 1) / 2;
        const int lit = half - (((limb * cq >> 15) + 1) >> 1);   // from the terminator to the limb it lights
        c.fill(kMoonX - half * A::kPx, y, 2 * half * A::kPx, A::kPx, 0x485678);
        // waxing on the right
        c.fill(kMoonX + (ph <= 0x80000000u ? half - lit : -half) * A::kPx, y, lit * A::kPx, A::kPx, 0xf2ecd2);
    }
}
}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect a) {
    const State& s = *static_cast<const State*>(in.st);
    const int n = s.n > cap::kWorldChannels ? cap::kWorldChannels : s.n;   // a copy: clamp what we index with
    const int awake = in.rest < kRestTicks ? kRestTicks - in.rest : 0;
    (void)a;   // the scene always fills the screen
    moon(c, in.cycle);
    if (in.knobs[kCoupling] > 20) {   // bright while the swarm is far from the beat
        const uint32_t col = in.readings[0] >= 0x8000 ? 0xf0e078 : 0x8a8a48;
        for (const auto& p : kPairs)
            if (p[0] < n && p[1] < n)
                A::dots(c, kHome[p[0]][0], kHome[p[0]][1], kHome[p[1]][0], kHome[p[1]][1], 12, col);
    }
    for (int i = n; i < cap::kWorldChannels; ++i) {
        if (!s.here[i]) continue;
        int x, y;
        whereIs(s, i, x, y);
        cluster(c, i, x, y, 0, 0, 0);
    }
    if (in.channel < cap::kWorldChannels) {   // the lane's cluster, or its empty home
        int x, y;
        whereIs(s, in.channel, x, y);
        if (in.channel >= n) {
            x = kHome[in.channel][0];
            y = kHome[in.channel][1];
        }
        static constexpr int8_t kRing[16][2] = {{42, 0},   {39, 16},  {30, 30},  {16, 39},   {0, 42},    {-16, 39},
                                                {-30, 30}, {-39, 16}, {-42, 0},  {-39, -16}, {-30, -30}, {-16, -39},
                                                {0, -42},  {16, -39}, {30, -30}, {39, -16}};
        for (const auto& d : kRing)
            c.fill(A::snap(x + d[0]) - A::kPx, A::snap(y + d[1]), 3 * A::kPx, 2 * A::kPx, mineIn(in), 230);
    }
    uint32_t edge = kMoonlit;
    for (int i = 0; i < n; ++i) {
        int x, y;
        whereIs(s, i, x, y);
        const int since = s.lastFlash[i] + in.rest,
                  flash = since < (int)kFlashTicks ? kFlashSteps - since * kFlashSteps / (int)kFlashTicks : 0;
        const int swell = ((int)(s.phase[i] >> 24) * kSwellSteps >> 8) * awake / kRestTicks;
        for (const auto& r : kReeds)
            if (r.fly == i && s.here[i] >= kArrive)
                c.fill(r.x * A::kPx, r.y * A::kPx, A::kPx, r.h * A::kPx, in.lane[i] ? in.lane[i] : kMid, 50 * flash);
        cluster(c, i, x, y, swell, flash, in.lane[i]);
        if (i == kByBeaver) edge = gfx::mix(in.lane[i] ? in.lane[i] : kMid, kMoonlit, 56 * flash);
        if (flash) reflect(c, x, y, 256 * flash / kFlashSteps, in.lane[i]);
        else if (swell * 4 >= 3 * kSwellSteps) reflect(c, x, y, 64, 0);
    }
    if (in.pets && in.cast) company(c, *in.pets, *in.cast, edge);
}

}   // namespace fireflies
}   // namespace worlds
