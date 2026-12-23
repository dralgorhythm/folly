// Aftershock kernel. Integer only; the face (drawing) is in AftershockFace.cpp.
//
// (A player reads GAP for WIDTH, and "answers" for echoes: an echo is what the delay makes.)
// A heard hit of velocity v starts a pulse at position x in a corridor of width W ticks. It echoes off
// each wall in turn, so echoes fall alternately 2x and 2(W - x) ticks apart: POSITION at the centre gives
// even echoes, off centre a long-short shuffle. Each echo keeps ABSORB of the velocity before it and the
// pulse dies under a floor. Each bounce scales W by DRIFT: under 1 the walls close and the roll speeds up
// to its end (they meet at the per-step hit cap); over 1 they open and it slows (Omori, p = 1).
// Echo k is on channel min(k, 2) (first, second, tail) at rank min(k, kRanks - 1): Energy lengthens the
// tail, and the snare can answer the kick's first echo.
//
// Time-invariant at Mischief 0: a roll depends only on its shock's velocity and the knobs, never on the
// tick or the seed, so the same input hits always give the same rolls, and with a looping input CYCLE
// loops exactly. Mischief draws by transport tick, so each pass of a loop differs.
#include "worlds/Aftershock.h"

#include <string.h>

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace aftershock {
namespace {

enum Purpose : uint8_t { kPurposeMischief = 1 };

// WIDTH: musical echo periods, from a 32nd to a quarter, one per detent.
constexpr uint32_t kWidths[] = {cap::kTicksPerStep / 2, kTicksPerBeat / 6, cap::kTicksPerStep, kTicksPerBeat / 3,
                                kTicksPerBeat / 2, kTicksPerBeat * 2 / 3, kTicksPerBeat * 3 / 4, kTicksPerBeat};
constexpr int kWidthCount = sizeof(kWidths) / sizeof(kWidths[0]);

// The walls may not come closer than the host lets one channel hit: past that the ball is at rest.
constexpr uint32_t kMinGapQ8 = kMinHitGap << 8;
// A corridor wider than two bars has let the sound out.
constexpr uint32_t kMaxWidthQ8 = (2 * kTicksPerBar) << 8;
static_assert(kMaxWidthQ8 * 112 / 64 >> 8 < 65536, "a flight must fit Pulse::gap");
constexpr uint32_t kMaxRollTicks = kMaxRollBars * kTicksPerBar;
static_assert(kMaxRollTicks < 65536, "a roll's age must fit Pulse::age");

// MISCHIEF: each echo has mischief * 258 / 65536 chance (one in four half way, one in two at the top) of a flare: its velocity jumps
// at least a third of the way to the shock's (never past it) by a Gutenberg-Richter step (each size half as likely as the one
// below it) and its next flight is nudged up to an eighth of itself. A stray loud aftershock and a drag in the roll.
// Shy (WorldIn): half the chance, from an eighth of the way, 3 ticks at most.
constexpr uint32_t kMischiefScale = 258, kShyScale = 129;
constexpr uint32_t kFlareSizes = 8, kFlareLeast = 3;   // a size's share: (size + 1 + least) of (sizes + least)
constexpr int kDragShare = 8, kDragLeast = 3;

constexpr int kDriftRest = 64, kDriftDead = 2;   // DRIFT: a little dead band, so the corridor is easy to hold still

uint32_t flightQ8(const Pulse& p, const uint8_t* k) {
    const uint32_t q = positionQ(k[kPosition]);
    return (uint32_t)((uint64_t)p.wQ8 * (p.side ? 128 - q : q) / 64) + p.frac;
}

void fly(Pulse& p, const uint8_t* k, int nudge) {
    const uint32_t f = flightQ8(p, k);
    int32_t g = (int32_t)(f >> 8) + nudge;
    p.frac = (uint8_t)(f & 255);
    if (g < (int32_t)kMinHitGap) g = kMinHitGap;
    p.gap = p.wait = (uint16_t)g;
}

int quietest(const State& s) {
    int best = 0;
    for (int i = 0; i < kPulses; ++i) {
        if (!s.p[i].wQ8) return i;
        if (s.p[i].vel < s.p[best].vel) best = i;
    }
    return best;
}

int loudest(const State& s) {
    int best = -1;
    for (int i = 0; i < kPulses; ++i)
        if (s.p[i].wQ8 && (best < 0 || s.p[i].vel > s.p[best].vel)) best = i;
    return best;
}

void reset(void* p, uint32_t, const uint8_t*) {
    State& s = *static_cast<State*>(p);
    s = State{};
    for (uint8_t& q : s.quiet) q = 255;
    s.flared = 255;
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    const uint8_t* k = in.knobs;
    memcpy(s.knobs, k, sizeof s.knobs);
    if (s.flared < 255) ++s.flared;
    for (uint8_t& q : s.quiet) if (q < 255) ++q;

    // Live pulses first, so a shock heard this tick first echoes a full flight later.
    for (int i = 0; i < kPulses; ++i) {
        Pulse& p = s.p[i];
        if (!p.wQ8) continue;
        ++p.age;
        if (--p.wait) continue;
        const uint32_t v = echoVel(p, k);   // the roll's envelope: a flare never lengthens it
        if (v < kFloor) { p = Pulse{}; continue; }
        uint32_t heardVel = v;
        int nudge = 0;
        if (in.mischief) {
            const uint32_t r = core::rnd(in.seed, (uint8_t)i, in.tick, kPurposeMischief);
            if ((r & 0xFFFF) < in.mischief * (in.shyMischief ? kShyScale : kMischiefScale)) {
                const uint32_t size = (uint32_t)__builtin_ctz((r >> 16) | 0x80u);   // 0..7, each half as likely
                const uint32_t least = in.shyMischief ? 0 : kFlareLeast;
                if (v < p.shock) heardVel += (p.shock - v) * (size + 1 + least) / (kFlareSizes + least);
                const int far = p.gap / kDragShare, drag = in.shyMischief || far < kDragLeast ? kDragLeast : far;
                nudge = (int)((r >> 24) % (uint32_t)(2 * drag + 1)) - drag;
                out.mischiefFired = 1;
                s.flared = 0;
            }
        }
        const uint8_t echo = p.bounce;
        const uint8_t ch = echo < kTail ? echo : (uint8_t)kTail;
        // Two rolls on one channel closer than kMinHitGap: the earlier echo stands, the later is swallowed
        // (its roll goes on), so every channel stays inside the host's per-step cap.
        if (s.quiet[ch] >= kMinHitGap && out.n < out.cap) {
            s.quiet[ch] = 0;
            out.hits[out.n++] = WorldHit{ch, (uint8_t)heardVel,
                                         (uint8_t)(p.side ? 127 : 0),   // which wall: a LISTEN on value pans it ping-pong
                                         (uint8_t)(echo < cap::kRanks ? echo : cap::kRanks - 1)};
        }
        if (!bounce(p, k, v, nudge)) p = Pulse{};
    }

    // The input bus: each heard hit is a main shock.
    for (int h = 0; h < in.nHeard && in.heard; ++h) {
        if (in.heard[h].vel < kFloor) continue;
        begin(s.p[quietest(s)], k, in.heard[h].vel);
    }

    // Readings. Tension: the live echo energy (sum of what each roll last sounded). Phase: the loudest
    // roll's flight, a triangle from the listener to the wall and back. Spread: its corridor width,
    // full at two beats.
    uint32_t energy = 0;
    for (const Pulse& p : s.p) energy += p.wQ8 ? p.vel : 0;
    out.readings[0] = (uint16_t)(energy >= 127 ? 65535 : energy * 65535 / 127);
    const int l = loudest(s);
    if (l < 0) {
        out.readings[1] = out.readings[2] = 0;
        return;
    }
    const Pulse& p = s.p[l];
    const uint32_t f = (uint32_t)(p.gap - p.wait) * 65536 / p.gap;   // 0..65535 through the flight
    out.readings[1] = (uint16_t)(f < 32768 ? f * 2 : (65536 - f) * 2 - 1);
    const uint32_t spread = (uint32_t)((uint64_t)p.wQ8 * 65535 / ((2 * kTicksPerBeat) << 8));
    out.readings[2] = (uint16_t)(spread > 65535 ? 65535 : spread);
}

}   // namespace

void begin(Pulse& p, const uint8_t* k, uint8_t vel) {
    p = Pulse{};
    p.wQ8 = widthTicks(k[kWidth]) << 8;
    p.vel = p.shock = vel;
    fly(p, k, 0);
}

uint32_t echoVel(const Pulse& p, const uint8_t* k) { return p.vel * absorbQ8(k[kAbsorb]) >> 8; }

bool bounce(Pulse& p, const uint8_t* k, uint32_t vel, int nudge) {
    p.vel = (uint8_t)vel;
    if (p.bounce < 255) ++p.bounce;
    p.side ^= 1;
    p.wQ8 = (uint32_t)((uint64_t)p.wQ8 * driftQ8(k[kDrift]) >> 8);
    if (p.wQ8 < kMinGapQ8 || p.wQ8 > kMaxWidthQ8) return false;
    fly(p, k, nudge);
    return p.age + p.wait < kMaxRollTicks;   // else the next echo would fall past the roll's horizon
}

uint32_t widthTicks(uint8_t w) { return kWidths[w * kWidthCount / 128]; }
uint32_t positionQ(uint8_t x) { return 16 + x * 96u / 127; }
uint32_t absorbQ8(uint8_t a) { return 240 - a * 112u / 127; }
uint32_t driftQ8(uint8_t d) {
    const int off = (int)d - kDriftRest;
    return (uint32_t)(256 + (off > kDriftDead || off < -kDriftDead ? off * 3 / 2 : 0));
}

void draw(const void* st, gfx::Canvas& c, WorldRect area, uint32_t accent);   // AftershockFace.cpp
void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);                 // AftershockFace.cpp

// What the hand steps through (World.h KnobStop).
DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kWidthName[kWidthCount] = {"1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4T", "1/8 DOT", "1/4"};
    const uint8_t v = knobs[knob];
    switch (knob) {
        case kWidth: { const int i = v * kWidthCount / 128; return {(uint8_t)i, 0, kWidthName[i]}; }
        case kPosition: return {(uint8_t)(positionQ(v) - positionQ(0)), v};
        case kAbsorb: return {(uint8_t)(absorbQ8(0) - absorbQ8(v)), v};
        default: {   // the dead band is one stop, and reads as its middle
            const int still = kDriftRest - kDriftDead;
            return driftQ8(v) == driftQ8(kDriftRest) ? KnobStop{(uint8_t)still, kDriftRest} : KnobStop{(uint8_t)(v < still ? v : v - 2 * kDriftDead), v};
        }
    }
}

const WorldDesc kDesc = {
    core::unit::Aftershock, "Aftershock",
    {{"GAP", 72}, {"POSITION", 64}, {"ABSORB", 64}, {"DRIFT", 64}},
    kChannels,
    {"FIRST", "SECOND", "TAIL"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset, tick, draw, face,
    kPreset, kPresets, Ear::Needs, 0, stop,
};

const WorldPreset kPreset[kPresets] = {
    {"Corridor", {72, 64, 64, 64}},   // even 8ths, about a bar of tail
    {"Shuffle", {40, 92, 72, 64}},         // a 16th corridor entered off centre: long-short, a triplet swing
    {"Dropped ball", {120, 64, 24, 30}},   // a quarter that closes: the roll speeds up to its end
    {"Seismic", {40, 64, 40, 100}},        // a 16th that opens: Omori's thinning tail
};

}   // namespace aftershock
}   // namespace worlds
