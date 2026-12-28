// Aftershock kernel. A hit of velocity v starts a pulse at x in a corridor W ticks wide (WIDTH, labelled GAP). It
// echoes off each wall in turn, alternately 2x and 2(W - x) ticks apart, keeping ABSORB of its velocity, until it falls
// under a floor. DRIFT scales W at each bounce. Echo k is on channel min(k, 2). Its rank is how faint it is against its
// shock, so Energy sets how far down a roll is heard, and every channel has hits at GROUND.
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

// the echo period, a 32nd to a quarter
constexpr uint32_t kWidths[] = {cap::kTicksPerStep / 2, kTicksPerBeat / 6,     cap::kTicksPerStep,    kTicksPerBeat / 3,
                                kTicksPerBeat / 2,      kTicksPerBeat * 2 / 3, kTicksPerBeat * 3 / 4, kTicksPerBeat};
constexpr int kWidthCount = sizeof(kWidths) / sizeof(kWidths[0]);

// Closer than this the host would drop hits, so the roll ends.
constexpr uint32_t kMinGapQ8 = kMinHitGap << 8;
constexpr uint32_t kMaxWidthQ8 = (2 * kTicksPerBar) << 8;
static_assert(kMaxWidthQ8 * 112 / 64 >> 8 < 65536, "a flight must fit Pulse::gap");
constexpr uint32_t kMaxRollTicks = kMaxRollBars * kTicksPerBar;
static_assert(kMaxRollTicks < 65536, "a roll's age must fit Pulse::age");

// MISCHIEF: an echo flares with a chance of mischief * 258 / 65536 (half at the top). Its velocity jumps at least a
// third of the way to the shock's, each size half as likely as the one below, and its next flight moves by up to an
// eighth.
constexpr uint32_t kMischiefScale = 258;
constexpr uint32_t kFlareSizes = 8, kFlareLeast = 3;   // a flare of size s: (s + 1 + least) of (sizes + least)
constexpr int kDragShare = 8, kDragLeast = 3;

constexpr int kDriftRest = 64, kDriftDead = 2;   // DRIFT's dead band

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

// The first alone is rank 0; the next two, and any at a quarter of the shock or more, are 1; to an eighth, 2.
uint8_t rankOf(int echo, uint32_t vel, uint32_t shock) {
    if (!echo) return 0;
    return echo <= kTail || vel * 4 >= shock ? 1 : vel * 8 >= shock ? 2 : 3;
}

// A louder echo lands on `ch` too soon after pulse i's for both to sound: the louder one plays.
bool yields(const State& s, int i, int ch, uint32_t vel, const uint8_t* k) {
    for (int j = 0; j < kPulses; ++j) {
        const Pulse& p = s.p[j];
        // from i on they have not counted this tick yet
        if (j != i && p.wQ8 && p.wait < kMinHitGap + (j > i) && channelOf(p.bounce) == ch && echoVel(p, k) > vel)
            return true;
    }
    return false;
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
    for (uint8_t& q : s.quiet)
        if (q < 255) ++q;

    // Live pulses first, so a shock heard this tick first echoes a full flight later
    for (int i = 0; i < kPulses; ++i) {
        Pulse& p = s.p[i];
        if (!p.wQ8) continue;
        ++p.age;
        if (--p.wait) continue;
        const uint32_t v = echoVel(p, k);   // a flare never lengthens the roll
        if (v < kFloor) {
            p = Pulse{};
            continue;
        }
        uint32_t heardVel = v;
        int nudge = 0;
        if (in.mischief) {
            const uint32_t r = core::rnd(in.seed, (uint8_t)i, in.tick, kPurposeMischief);
            if ((r & 0xFFFF) < in.mischief * kMischiefScale) {
                const uint32_t size = (uint32_t)__builtin_ctz((r >> 16) | 0x80u);   // 0..7, each half as likely
                if (v < p.shock) heardVel += (p.shock - v) * (size + 1 + kFlareLeast) / (kFlareSizes + kFlareLeast);
                const int far = p.gap / kDragShare, drag = far < kDragLeast ? kDragLeast : far;
                nudge = (int)((r >> 24) % (uint32_t)(2 * drag + 1)) - drag;
                out.mischiefFired = 1;
                if (s.flared >= kBatTicks) s.flared = 0;
            }
        }
        const uint8_t ch = (uint8_t)channelOf(p.bounce);
        if (s.quiet[ch] >= kMinHitGap && out.n < out.cap && !yields(s, i, ch, v, k)) {
            s.quiet[ch] = 0;
            out.hits[out.n++] = WorldHit{ch, (uint8_t)heardVel,
                                         (uint8_t)(p.side ? 127 : 0),   // which wall, so a LISTEN can pan it
                                         rankOf(p.bounce, v, p.shock)};
        }
        if (!bounce(p, k, v, nudge)) p = Pulse{};
    }

    for (int h = 0; h < in.nHeard && in.heard; ++h) {
        if (in.heard[h].vel < kFloor) continue;
        begin(s.p[quietest(s)], k, in.heard[h].vel);
    }

    // TENSION: the sum of the live rolls' velocities. PHASE: the loudest roll's flight, out to the wall and back.
    // SPREAD: its width, full at two beats.
    uint32_t energy = 0;
    for (const Pulse& p : s.p) energy += p.wQ8 ? p.vel : 0;
    out.readings[0] = (uint16_t)(energy >= 127 ? 65535 : energy * 65535 / 127);
    const int l = loudest(s);
    if (l < 0) {
        out.readings[1] = out.readings[2] = 0;
        return;
    }
    const Pulse& p = s.p[l];
    const uint32_t f = (uint32_t)(p.gap - p.wait) * 65536 / p.gap;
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
    return p.age + p.wait < kMaxRollTicks;
}

uint32_t widthTicks(uint8_t w) { return kWidths[w * kWidthCount / 128]; }
uint32_t positionQ(uint8_t x) { return 16 + x * 96u / 127; }
uint32_t absorbQ8(uint8_t a) { return 240 - a * 112u / 127; }
uint32_t driftQ8(uint8_t d) {
    const int off = (int)d - kDriftRest;
    return (uint32_t)(256 + (off > kDriftDead || off < -kDriftDead ? off * 3 / 2 : 0));
}

void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);

DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kWidthName[kWidthCount] = {"1/32", "1/16T", "1/16",    "1/8T",
                                                            "1/8",  "1/4T",  "1/8 DOT", "1/4"};
    const uint8_t v = knobs[knob];
    switch (knob) {
        case kWidth: {
            const int i = v * kWidthCount / 128;
            return {(uint8_t)i, 0, kWidthName[i]};
        }
        case kPosition: return {(uint8_t)(positionQ(v) - positionQ(0)), v};
        case kAbsorb: return {(uint8_t)(absorbQ8(0) - absorbQ8(v)), v};
        default: {   // the dead band is one stop and reads as its middle
            const int still = kDriftRest - kDriftDead;
            return driftQ8(v) == driftQ8(kDriftRest) ? KnobStop{(uint8_t)still, kDriftRest}
                                                     : KnobStop{(uint8_t)(v < still ? v : v - 2 * kDriftDead), v};
        }
    }
}

const WorldDesc kDesc = {
    core::unit::Aftershock,
    "Aftershock",
    {{"GAP", 72}, {"POSITION", 64}, {"ABSORB", 64}, {"DRIFT", 64}},
    kChannels,
    {"FIRST", "SECOND", "TAIL"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset,
    tick,
    face,
    kPreset,
    kPresets,
    Ear::Needs,
    0,
    stop,
};

const WorldPreset kPreset[kPresets] = {
    {"Corridor", {72, 64, 64, 64}},
    {"Shuffle", {40, 92, 72, 64}},   // a 16th entered off centre: long-short
    {"Dropped ball", {120, 64, 24, 30}},
    {"Seismic", {40, 64, 40, 100}},
};

}   // namespace aftershock
}   // namespace worlds
