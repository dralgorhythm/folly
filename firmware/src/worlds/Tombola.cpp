// Tombola kernel. TombolaFace.cpp draws it.
//
// The hexagon is fixed, flat side down. SPIN turns gravity on the grid: every `period` ticks, `clicks` clicks of 7.5
// degrees. Low BOUNCE makes each click a short phrase that repeats; high, the beads never settle and no bar repeats.
//
// Each tick, per bead: gravity, move, then the other beads, then the walls. Only the hardest wall of a corner sounds,
// at most once per kMinHitGap. Loudness is the strike's speed against a fall across the hexagon at this GRAVITY, so
// GRAVITY moves time and not level; rank is a band of it. Value is the wall, 0..127.
//
// The seed only places the beads. MISCHIEF may knock a striking bead sideways. A heard hit throws every bead up against
// gravity.
#include "worlds/Tombola.h"

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"
#include "worlds/Q15Sine.h"

#pragma GCC poison float double

// Code that runs on a bar line or a knob turn, not every tick: compiled for size.
#if defined(__GNUC__) && !defined(__clang__)
#define TOMBOLA_COLD __attribute__((noinline, optimize("Os")))
#else
#define TOMBOLA_COLD __attribute__((noinline))
#endif

namespace worlds {
namespace tombola {
namespace {

enum Purpose : uint8_t { kPurposePlace = 1, kPurposeMischief };

constexpr int kClicksPerTurn = 48;   // 7.5 degrees
constexpr int kClicksPerWall = kClicksPerTurn / kEdges;
// Outward wall normals, Q15: wall e lies between corners e and e + 1, at 30 + 60e degrees (y down)
constexpr int32_t kNormal[kEdges][2] = {{28378, 16384},   {0, 32767},  {-28378, 16384},
                                        {-28378, -16384}, {0, -32767}, {28378, -16384}};
constexpr int32_t kRadii[kMaxBalls] = {1500, 1250, 1700, 1350, 1600, 1150, 1800, 1420};   // world units
constexpr int32_t kMaxSpeedQ4 = 30000;   // keeps every product in range
// A strike sounds when its speed into the wall is over vRef / kFloorDiv; quieter is a bead settling.
constexpr int32_t kFloorDiv = 14;
constexpr int kVelFloor = 18;   // the softest strike that sounds
constexpr int kLoudMul = 3;   // a strike at vRef / kLoudMul is 127
constexpr uint8_t kRankVel[cap::kRanks - 1] = {100, 76, 56};   // rank 0 from 100, 1 from 76, 2 from 56, else 3
constexpr int kDrag = 6;   // a bead on a wall loses 1/64 of its sliding speed a tick
constexpr int32_t kStickQ4 = 24;   // slower than this along a wall it stops, so beads settle
constexpr uint32_t kTensionLeak = 4;
// MISCHIEF: each strike has a chance of mischief * 129 / 65536 (25% at the top) of knocking the bead sideways by up to
// half vRef.
constexpr uint32_t kMischiefScale = 129;
constexpr int kShakeDiv = 3;   // a heard hit at 127 throws the beads up at vRef / kShakeDiv

int32_t clampSpeed(int32_t v) { return v > kMaxSpeedQ4 ? kMaxSpeedQ4 : v < -kMaxSpeedQ4 ? -kMaxSpeedQ4 : v; }
int32_t mulQ15(int32_t a, int32_t b) { return (int32_t)wmath::shrFloor((int64_t)a * b + (1 << 14), 15); }
int32_t moveQ4(int32_t v) { return (int32_t)wmath::shrFloor(v + (1 << (kVelShift - 1)), kVelShift); }
// clicks * 2^32 / 48 exactly (2^32 / 48 = 89478485 + 1/3), without a 64-bit division
uint32_t clickPhase(int clicks) { return (uint32_t)clicks * 89478485u + (uint32_t)clicks / 3; }
static_assert(kClicksPerTurn == 48, "clickPhase is written for 48 clicks a turn");

struct Gravity {
    int32_t x, y;
};
Gravity gravity(int clicks, int32_t g) {
    const uint32_t ph = clickPhase(clicks);
    return Gravity{-mulQ15(g, wmath::sinQ15(ph)), mulQ15(g, wmath::cosQ15(ph))};
}

uint8_t rankOf(int vel) {
    for (int r = 0; r < cap::kRanks - 1; ++r)
        if (vel >= kRankVel[r]) return (uint8_t)r;
    return cap::kRanks - 1;
}

TOMBOLA_COLD void place(State& s, uint32_t seed) {
    for (int i = 0; i < kMaxBalls; ++i) {
        const uint32_t r = core::rnd(seed, (uint8_t)i, 0, kPurposePlace);
        const int32_t d = (int32_t)((r & 0xFFFF) * (uint32_t)(kApothem / 2) >> 16);
        Ball& b = s.b[i];
        b = Ball{};
        b.x = (int16_t)mulQ15(d, wmath::cosQ15(r & 0xFFFF0000u));
        b.y = (int16_t)mulQ15(d, wmath::sinQ15(r & 0xFFFF0000u));
        b.quiet = 255;
    }
}

void refresh(State& s, uint8_t gravityKnob) {
    if (s.gravityAs == gravityKnob) return;
    // vRef = sqrt(2 g d) for d = two apothems, in Q4: sqrt(4 * A * gQ4 * 16)
    s.vRef = (uint16_t)wmath::isqrt64((uint64_t)64 * kApothem * (uint64_t)gravityQ4(gravityKnob));
    s.gravityAs = gravityKnob;
}

TOMBOLA_COLD void reset(void* p, uint32_t seed, const uint8_t* k) {
    State& s = *static_cast<State*>(p);
    s = State{};
    place(s, seed);
    s.gravityAs = 255;
    refresh(s, k[kGravity]);
    s.n = (uint8_t)balls(k[kBalls]);
    s.hitAge = s.hop = 255;
}

// Two beads that overlap part along the line between them, half each, and trade the speed they close at (with BOUNCE).
void collide(Ball& a, Ball& b, int32_t ra, int32_t rb, uint32_t e) {
    const int32_t dx = b.x - a.x, dy = b.y - a.y, reach = ra + rb;
    if (dx >= reach || dx <= -reach || dy >= reach || dy <= -reach) return;
    const int64_t d2 = (int64_t)dx * dx + (int64_t)dy * dy;
    if (d2 >= (int64_t)reach * reach) return;
    int32_t dist = (int32_t)wmath::isqrt64((uint64_t)d2);
    int32_t nx = 32767, ny = 0;
    if (dist > 0) {
        nx = dx * 32767 / dist;   // |dx| < reach: fits 32 bits
        ny = dy * 32767 / dist;
    } else {
        dist = 0;
    }
    const int32_t over = reach - dist, half = (over + 1) / 2;
    a.x = (int16_t)(a.x - mulQ15(half, nx));
    a.y = (int16_t)(a.y - mulQ15(half, ny));
    b.x = (int16_t)(b.x + mulQ15(half, nx));
    b.y = (int16_t)(b.y + mulQ15(half, ny));
    const int32_t closing = mulQ15(a.vx - b.vx, nx) + mulQ15(a.vy - b.vy, ny);   // > 0: a moves into b
    if (closing <= 0) return;
    const int32_t j = (int32_t)((256 + e) * (uint32_t)closing >> 9);   // equal masses: each takes half of (1 + e)
    a.vx = (int16_t)clampSpeed(a.vx - mulQ15(j, nx));
    a.vy = (int16_t)clampSpeed(a.vy - mulQ15(j, ny));
    b.vx = (int16_t)clampSpeed(b.vx + mulQ15(j, nx));
    b.vy = (int16_t)clampSpeed(b.vy + mulQ15(j, ny));
}

struct Strike {
    int32_t vn;
    int edge;
};

// Keeps a bead inside the hexagon and returns its hardest strike this tick (vn 0 if none). Walls e and e + 3 face
// opposite ways, so three products give all six distances.
Strike walls(Ball& b, int32_t r, uint32_t e) {
    Strike hard{0, -1};
    const int32_t lim = kApothem - r;
    int32_t p[kEdges / 2];
    for (int w = 0; w < kEdges / 2; ++w) p[w] = mulQ15(b.x, kNormal[w][0]) + mulQ15(b.y, kNormal[w][1]);
    for (int w = 0; w < kEdges; ++w) {
        const int32_t d = (w < kEdges / 2 ? p[w] : -p[w - kEdges / 2]) - lim;
        if (d <= 0) continue;
        const int32_t nx = kNormal[w][0], ny = kNormal[w][1];
        b.x = (int16_t)(b.x - mulQ15(d, nx));
        b.y = (int16_t)(b.y - mulQ15(d, ny));
        int32_t vx = b.vx, vy = b.vy;
        const int32_t vn = mulQ15(vx, nx) + mulQ15(vy, ny);
        if (vn > 0) {
            const int32_t j = (int32_t)((256 + e) * (uint32_t)vn >> 8);
            vx -= mulQ15(j, nx);
            vy -= mulQ15(j, ny);
            if (vn > hard.vn) hard = Strike{vn, w};
        }
        // Along the wall (tangent (-ny, nx)): a little drag, and a slow bead stops
        const int32_t vt = mulQ15(vx, -ny) + mulQ15(vy, nx);
        const int32_t cut = vt > -kStickQ4 && vt < kStickQ4 ? vt : (int32_t)wmath::shrFloor(vt, kDrag);
        vx -= mulQ15(cut, -ny);
        vy -= mulQ15(cut, nx);
        b.vx = (int16_t)clampSpeed(vx);
        b.vy = (int16_t)clampSpeed(vy);
    }
    return hard;
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    const uint8_t* k = in.knobs;
    refresh(s, k[kGravity]);
    s.n = (uint8_t)balls(k[kBalls]);
    const int n = s.n;
    const uint32_t e = bounceQ8(k[kBounce]);
    const int32_t vRef = s.vRef ? s.vRef : 1;
    if (s.hitAge < 255) ++s.hitAge;
    if (s.hop < 255) ++s.hop;
    if (s.turnAge < 255) ++s.turnAge;

    const Spin sp = spin(k[kSpin]);
    if (sp.dir && in.tick % sp.period == 0) {
        int a = (int)(s.angle % kClicksPerTurn) + sp.dir * sp.clicks;
        s.angle = (uint32_t)((a + kClicksPerTurn) % kClicksPerTurn);
        s.turned = (int8_t)(sp.dir * sp.clicks);
        s.turnAge = 0;
    }
    const Gravity g = gravity((int)s.angle, gravityQ4(k[kGravity]));

    int32_t shake = 0;
    for (int h = 0; h < in.nHeard && in.heard; ++h) shake += in.heard[h].vel;
    if (shake > 127) shake = 127;
    const int32_t throwQ4 = shake * vRef / (127 * kShakeDiv);
    const int32_t gLen = gravityQ4(k[kGravity]);

    for (int i = 0; i < n; ++i) {
        Ball& b = s.b[i];
        if (b.quiet < 255) ++b.quiet;
        int32_t vx = b.vx + g.x, vy = b.vy + g.y;
        if (throwQ4 && gLen) {
            vx -= throwQ4 * g.x / gLen;
            vy -= throwQ4 * g.y / gLen;
        }
        b.vx = (int16_t)clampSpeed(vx);
        b.vy = (int16_t)clampSpeed(vy);
        b.x = (int16_t)(b.x + moveQ4(b.vx));
        b.y = (int16_t)(b.y + moveQ4(b.vy));
    }
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) collide(s.b[i], s.b[j], ballRadius(i), ballRadius(j), e);

    uint32_t ke = 0;   // in units per tick (Q0), so eight beads at full speed fit 32 bits
    int32_t x0 = kRadius, x1 = -kRadius, y0 = kRadius, y1 = -kRadius;
    for (int i = 0; i < n; ++i) {
        Ball& b = s.b[i];
        const Strike hit = walls(b, ballRadius(i), e);
        if (hit.vn * kFloorDiv > vRef && b.quiet >= kMinHitGap && out.n < out.cap) {
            int vel = kVelFloor + (127 - kVelFloor) * hit.vn * kLoudMul / vRef;   // vn <= kMaxSpeedQ4: fits 32 bits
            if (vel > 127) vel = 127;
            out.hits[out.n++] = WorldHit{(uint8_t)i, (uint8_t)vel, edgeValue(hit.edge), rankOf(vel)};
            b.quiet = 0;
            b.edge = (uint8_t)hit.edge;
            s.hitEdge = (uint8_t)hit.edge;
            s.hitVel = (uint8_t)vel;
            s.hitAge = 0;
            if (in.mischief) {
                const uint32_t r = core::rnd(in.seed, (uint8_t)i, in.tick, kPurposeMischief);
                if ((r & 0xFFFF) < in.mischief * kMischiefScale) {
                    // along the wall it struck, either way
                    const int32_t kick =
                        (int32_t)((r >> 16 & 0x7FFF) * (uint32_t)(vRef / 2) >> 15) * ((r >> 31) ? 1 : -1);
                    b.vx = (int16_t)clampSpeed(b.vx + mulQ15(kick, -kNormal[hit.edge][1]));
                    b.vy = (int16_t)clampSpeed(b.vy + mulQ15(kick, kNormal[hit.edge][0]));
                    out.mischiefFired = 1;
                    s.hop = 0;
                }
            }
        }
        // truncates: defined for either sign
        const int32_t ux = b.vx / (1 << kVelShift), uy = b.vy / (1 << kVelShift);
        ke += (uint32_t)(ux * ux + uy * uy);
        if (b.x < x0) x0 = b.x;
        if (b.x > x1) x1 = b.x;
        if (b.y < y0) y0 = b.y;
        if (b.y > y1) y1 = b.y;
    }

    // TENSION: the beads' kinetic energy against n beads at vRef / 2, leaky-averaged. PHASE: gravity's turn (the bar,
    // when SPIN is still). SPREAD: the beads' bounding box against the hexagon's width.
    const uint32_t ref = (uint32_t)(vRef >> kVelShift) + 1;
    // ke * 64 / (full / 1024) reads ke / full in Q16, all in 32 bits
    const uint32_t full = (uint32_t)n * ref * ref / 4;
    const uint32_t q = ke * 64 / ((full >> 10) + 1);
    const uint32_t now = q > 65535 ? 65535 : q;
    s.energy = s.energy + (now >> kTensionLeak) - (s.energy >> kTensionLeak);
    out.readings[0] = (uint16_t)(s.energy > 65535 ? 65535 : s.energy);
    out.readings[1] = sp.dir ? (uint16_t)(clickPhase((int)s.angle) >> 16)
                             : (uint16_t)(((uint64_t)(in.tick % kTicksPerBar) << 16) / kTicksPerBar);
    const int32_t box = (x1 - x0 > y1 - y0 ? x1 - x0 : y1 - y0);
    out.readings[2] = (uint16_t)(n > 1 && box > 0 ? (box >= 2 * kRadius ? 65535 : box * 65535 / (2 * kRadius)) : 0);
}

}   // namespace

// SPIN: still at the centre, then outward each way: a wall a bar, a wall every two bars, a wall a half bar, a half wall
// a beat, a wall a beat, a click a step, two clicks a step. Left turns the other way.
constexpr Spin kSpinTable[] = {
    {kTicksPerBar, kClicksPerWall, 1},
    {2 * kTicksPerBar, kClicksPerWall, 1},
    {kTicksPerBar / 2, kClicksPerWall, 1},
    {kTicksPerBeat, kClicksPerWall / 2, 1},
    {kTicksPerBeat, kClicksPerWall, 1},
    {cap::kTicksPerStep, 1, 1},
    {cap::kTicksPerStep, 2, 1},
};
constexpr int kSpinRows = sizeof(kSpinTable) / sizeof(kSpinTable[0]);
static int spinRow(uint8_t s) {   // -1: still
    constexpr int kDead = 4, kWidth = (64 - kDead) / kSpinRows + 1;
    const int off = (int)s - 64, mag = off < 0 ? -off : off;
    if (mag < kDead) return -1;
    const int row = (mag - kDead) / kWidth;
    return row < kSpinRows ? row : kSpinRows - 1;
}
Spin spin(uint8_t s) {
    const int row = spinRow(s);
    if (row < 0) return Spin{kTicksPerBar, 0, 0};
    Spin r = kSpinTable[row];
    r.dir = s < 64 ? -1 : 1;
    return r;
}
// a fall from the centre to the floor: about 2 beats .. 1/2 beat
int32_t gravityQ4(uint8_t g) { return 12 + g * 140 / 127; }
uint32_t bounceQ8(uint8_t b) { return 40 + b * 210u / 127; }   // a strike keeps 16% .. 98% of its speed
int balls(uint8_t b) { return 1 + b * kMaxBalls / 128; }
int32_t ballRadius(int i) { return kRadii[i & (kMaxBalls - 1)]; }
uint8_t edgeValue(int e) { return (uint8_t)((e < 0 ? 0 : e >= kEdges ? kEdges - 1 : e) * 127 / (kEdges - 1)); }

void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);

// BOUNCE goes four a click, then two, then one: its low values hardly change a hit, its high ones make the pattern.
constexpr int kBounceTwos = 44, kBounceOnes = 80;
int bounceStop(int v) {
    if (v < kBounceTwos) return v / 4;
    if (v < kBounceOnes) return kBounceTwos / 4 + (v - kBounceTwos) / 2;
    return kBounceTwos / 4 + (kBounceOnes - kBounceTwos) / 2 + v - kBounceOnes;
}

DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    const uint8_t v = knobs[knob];
    if (knob == kBalls) return {(uint8_t)(balls(v) - 1), (int16_t)balls(v)};
    if (knob == kBounce) return {(uint8_t)bounceStop(v), v};
    if (knob != kSpin) return {v, v};
    const Spin s = spin(v);
    if (!s.dir) return {kSpinRows, 0, "STILL"};
    int row = spinRow(v);
    if (row < 2) row = 1 - row;   // the slower of the first two (a wall every two bars) comes first under the hand
    const int far = s.dir * (row + 1);
    return {(uint8_t)(kSpinRows + far), (int16_t)far};
}

const WorldDesc kDesc = {
    core::unit::Tombola,
    "Tombola",
    {{"SPIN", 72}, {"GRAVITY", 64}, {"BOUNCE", 48}, {"BALLS", 48}},
    kMaxBalls,
    {"TERRA", "WOAD", "OCHRE", "SAGE", "PLUM", "ROSE", "SLATE", "CREAM"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset,
    tick,
    face,
    kPreset,
    kPresets,
    Ear::Listens,
    0,
    stop,
};

const WorldPreset kPreset[kPresets] = {
    {"Tumble", {72, 64, 48, 48}},   // about 6 hits a bar
    {"Cartwheel", {88, 72, 40, 48}},   // about 10
    {"Drift", {120, 64, 60, 64}},
    {"Rattle", {88, 64, 100, 24}},   // never settles
};

}   // namespace tombola
}   // namespace worlds
