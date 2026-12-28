// Fireflies kernel: up to eight oscillators pulled toward each other and the beat (Kuramoto with a clock term).
// FirefliesFace.cpp draws them.
//
// Per tick, for each firefly i (phases in turns of 2^32, sines in Q15):
//   mf_i = r sin(psi - theta_i) = sy cos theta_i - sx sin theta_i   (the swarm's pull)
//   ck_i = sin(clock - theta_i)   (the beat's; without it the swarm drifts against the bar)
//   theta_i += w_i + K (mf_i + ck_i)   (a wrap past one turn is a hit on channel i)
// w_i advances by exact fractions over a fixed window, so rates realign exactly on whole bars.
// The dynamics run on s.t, which CYCLE restores. The clock and Mischief read the transport tick, so the beat holds and
// each pass of a loop draws anew.
#include "worlds/Fireflies.h"

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"
#include "worlds/Q15Sine.h"

#pragma GCC poison float double

namespace worlds {
namespace fireflies {
namespace {

using wmath::cosQ15;
using wmath::sinQ15;

constexpr uint64_t kTurn = (uint64_t)1 << 32;
enum Purpose : uint8_t { kPurposeSpread = 1, kPurposeOrder, kPurposePhase, kPurposeMischief };

// RATE as musical divisions
constexpr uint32_t kPeriods[] = {2 * kTicksPerBar,      kTicksPerBar,      kTicksPerBeat * 2, kTicksPerBeat,
                                 kTicksPerBeat * 2 / 3, kTicksPerBeat / 2, kTicksPerBeat / 4};
constexpr int kRates = sizeof(kPeriods) / sizeof(kPeriods[0]);
// The window for rates that are not a ladder: every period above divides it.
constexpr uint32_t kFreeWindow = 2 * kTicksPerBar;
static_assert(kFreeWindow % kPeriods[0] == 0 && kFreeWindow % kPeriods[kRates - 1] == 0,
              "window must hold whole flashes");

// DETUNE: below the centre, a seeded spread of +-(64 - knob) * 3/1024 of the base rate; the centre is unison; above it
// the pendulum ladder, realigning every 16 down to 1 bars.
constexpr int kDetuneCentre = 64;
constexpr int32_t kDetuneStepQ16 = 3 * 64;   // 3/1024 in Q16
constexpr int kLadderBars[] = {16, 8, 4, 2, 1};
constexpr int kLadders = sizeof(kLadderBars) / sizeof(kLadderBars[0]);

// COUPLING: K = knob^2 / 40960 of the base rate. Squared, so most of the travel is in the loose-to-locking zone. 2K
// plus the widest detune stays under one base rate, so a firefly never runs backwards.
constexpr uint32_t kCouplingDiv = 40960;
static_assert(2 * 127 * 127 * 1024 / kCouplingDiv + 64 * 3 < 1024, "coupling + detune must stay under the base rate");

// MISCHIEF: a flash has a chance of mischief * 129 / 65536 (25% at the top) of knocking that firefly's phase 1/8 to 3/8
// of a turn either way.
constexpr uint32_t kMischiefScale = 129;

int detuneSteps(uint8_t k) { return k < kDetuneCentre ? kDetuneCentre - k : 0; }

uint32_t ladderWindow(const uint8_t* knobs) { return (uint32_t)ladderBars(knobs[kDetune]) * kTicksPerBar; }

// Flashes of firefly i per window, Q16
uint64_t flashesQ16(const State& s, const uint8_t* knobs, int i) {
    if (ladderBars(knobs[kDetune])) return (uint64_t)ladderFlashes(knobs, i) << 16;
    const uint64_t base = kFreeWindow / periodTicks(knobs[kRate]);
    const int64_t f = 65536 + wmath::shrFloor((int64_t)detuneSteps(knobs[kDetune]) * kDetuneStepQ16 * s.spread[i], 15);
    return base * (uint64_t)f;
}

// Exact increment for tick c of a window: floor((c+1) R / W) - floor(c R / W), R in turns
uint32_t increment(uint64_t rq16, uint32_t c, uint32_t w) {
    return (uint32_t)((((uint64_t)(c + 1) * rq16) << 16) / w - (((uint64_t)c * rq16) << 16) / w);
}

// a half turn is INT32_MIN: no signed overflow
int32_t signedTurn(uint32_t ph) { return ph < 0x80000000u ? (int32_t)ph : -(int32_t)(0u - ph - 1u) - 1; }

uint8_t clamp7(int32_t v) { return (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v); }

void reset(void* p, uint32_t seed, const uint8_t* knobs) {
    State& s = *static_cast<State*>(p);
    s = State{};
    s.n = (uint8_t)count(knobs[kCount]);
    for (int i = 0; i < s.n; ++i) s.here[i] = kArrive;
    // One firefly per stratum of -1..1 with seeded jitter, dealt to channels in seeded order: every seed has the same
    // width of rates.
    uint8_t order[cap::kWorldChannels];
    for (int i = 0; i < cap::kWorldChannels; ++i) order[i] = (uint8_t)i;
    for (int i = cap::kWorldChannels - 1; i > 0; --i) {
        const int j = (int)(core::rnd(seed, (uint8_t)i, 0, kPurposeOrder) % (uint32_t)(i + 1));
        const uint8_t t = order[i];
        order[i] = order[j];
        order[j] = t;
    }
    constexpr int32_t kStratum = 65536 / cap::kWorldChannels;
    for (int i = 0; i < cap::kWorldChannels; ++i) {
        const int32_t jitter =
            (int32_t)(core::rnd(seed, (uint8_t)i, 0, kPurposeSpread) % (uint32_t)kStratum) - kStratum / 2;
        int32_t v = -32768 + kStratum / 2 + order[i] * kStratum + jitter;
        s.spread[i] = (int16_t)(v > 32767 ? 32767 : v);
    }
    // A spread swarm starts scattered. Unison and the ladder start together one tick before the first flash, so they
    // realign on tick 0 of each cycle.
    for (int i = 0; i < cap::kWorldChannels; ++i)
        s.phase[i] = detuneSteps(knobs[kDetune]) ? core::rnd(seed, (uint8_t)i, 0, kPurposePhase) : 0xFFFFFFFFu;
    for (uint16_t& f : s.lastFlash) f = 0xFFFF;
}

void tick(void* p, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(p);
    const uint8_t* k = in.knobs;
    const int n = count(k[kCount]);
    if (n > s.n)   // a firefly that joins starts a half turn from the first
        for (int i = s.n; i < n; ++i) s.phase[i] = s.phase[0] + 0x80000000u;
    if (n != s.n) s.moving = 1;
    s.n = (uint8_t)n;
    if (s.moving) {   // for the face
        s.moving = 0;
        for (int i = 0; i < cap::kWorldChannels; ++i) {
            const uint8_t to = i < n ? kArrive : 0;
            if (s.here[i] == to) continue;
            s.here[i] = (uint8_t)(s.here[i] < to ? s.here[i] + 1 : s.here[i] - 1);
            s.moving = 1;
        }
    }

    const uint32_t period = periodTicks(k[kRate]);
    const uint64_t w0 = kTurn / period;
    const uint32_t clock = (uint32_t)(((uint64_t)(in.tick % period) << 32) / period);
    const int64_t kAbs = (int64_t)(w0 * k[kCoupling] * k[kCoupling] / kCouplingDiv);
    const uint32_t win = ladderBars(k[kDetune]) ? ladderWindow(k) : kFreeWindow;
    const uint32_t c = s.t % win;

    int32_t sn[cap::kWorldChannels], cs[cap::kWorldChannels];
    int64_t sx = 0, sy = 0, cx = 0, cy = 0;
    for (int i = 0; i < n; ++i) {
        sn[i] = sinQ15(s.phase[i]);
        cs[i] = cosQ15(s.phase[i]);
        sx += cs[i];
        sy += sn[i];
        const uint32_t rel = s.phase[i] - clock;   // against the beat
        cx += cosQ15(rel);
        cy += sinQ15(rel);
    }
    sx /= n;
    sy /= n;
    cx /= n;
    cy /= n;
    const uint32_t swarmR = wmath::isqrt64((uint64_t)(sx * sx + sy * sy));   // Q15 coherence, 0..32767
    const uint32_t clockR = wmath::isqrt64((uint64_t)(cx * cx + cy * cy));   // with the beat

    uint32_t next[cap::kWorldChannels];
    uint8_t flashed = 0;
    for (int i = 0; i < n; ++i) {
        const int64_t mf = wmath::shrFloor(sy * cs[i] - sx * sn[i], 15);
        const int64_t ck = sinQ15(clock - s.phase[i]);
        const int64_t step = (int64_t)increment(flashesQ16(s, k, i), c, win) + wmath::shrFloor(kAbs * (mf + ck), 15);
        const uint64_t np = (uint64_t)s.phase[i] + (uint64_t)step;   // step > 0 by the coupling bound
        next[i] = (uint32_t)np;
        if (np >= kTurn) flashed |= (uint8_t)(1u << i);
    }
    for (int i = 0; i < n; ++i) {
        s.phase[i] = next[i];
        if (s.lastFlash[i] != 0xFFFF) ++s.lastFlash[i];
        if (!(flashed >> i & 1)) continue;
        s.lastFlash[i] = 0;
        if (out.n < out.cap)
            out.hits[out.n++] = WorldHit{(uint8_t)i, (uint8_t)(60 + (swarmR * 67 >> 15)),
                                         // 64 on the beat, above = late
                                         clamp7(64 + (signedTurn(clock) >> 25)), (uint8_t)(i * cap::kRanks / n)};
        if (in.mischief) {
            const uint32_t r = core::rnd(in.seed, (uint8_t)i, in.tick, kPurposeMischief);
            if ((r & 0xFFFF) < in.mischief * kMischiefScale) {
                const uint32_t kick = 0x20000000u + (((r >> 16) & 0x7FFF) << 15);   // 1/8 .. 3/8 turn
                s.phase[i] += (r >> 31) ? kick : 0u - kick;
                out.mischiefFired = 1;
            }
        }
    }
    ++s.t;

    // TENSION: 1 - coherence with the beat. PHASE: the clock at RATE. SPREAD: one turn minus the largest empty arc
    // between fireflies.
    out.readings[0] = (uint16_t)(65535 - (clockR > 32767 ? 32767 : clockR) * 2);
    out.readings[1] = (uint16_t)(clock >> 16);
    uint32_t sorted[cap::kWorldChannels];
    for (int i = 0; i < n; ++i) {
        uint32_t v = s.phase[i];
        int j = i;
        for (; j > 0 && sorted[j - 1] > v; --j) sorted[j] = sorted[j - 1];
        sorted[j] = v;
    }
    uint64_t gap = n ? kTurn - sorted[n - 1] + sorted[0] : kTurn;   // the arc that wraps past zero
    for (int i = 1; i < n; ++i)
        if (sorted[i] - sorted[i - 1] > gap) gap = sorted[i] - sorted[i - 1];
    out.readings[2] = n > 1 ? (uint16_t)(65535 - (gap >> 16 > 65535 ? 65535 : gap >> 16)) : 0;
}

}   // namespace

uint32_t periodTicks(uint8_t rateKnob) { return kPeriods[rateKnob * kRates / 128]; }
int count(uint8_t countKnob) { return 1 + countKnob * cap::kWorldChannels / 128; }
int ladderBars(uint8_t d) {
    return d > kDetuneCentre ? kLadderBars[(d - kDetuneCentre - 1) * kLadders / (127 - kDetuneCentre)] : 0;
}
int ladderFlashes(const uint8_t* knobs, int i) {
    const int bars = ladderBars(knobs[kDetune]), n = count(knobs[kCount]);
    const int k = (int)((uint32_t)bars * kTicksPerBar / periodTicks(knobs[kRate])) - n / 2;
    return (k < 1 ? 1 : k) + i;
}

void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);

// COUPLING goes four a click at both ends: below kPullsFrom it is too weak to pull, and past kAllLocked nothing more
// locks.
constexpr int kPullsFrom = 16, kAllLocked = 88;
int couplingStop(int v) {
    if (v < kPullsFrom) return v / 4;
    if (v < kAllLocked) return kPullsFrom / 4 + v - kPullsFrom;
    return kPullsFrom / 4 + kAllLocked - kPullsFrom + (v - kAllLocked) / 4;
}

DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kRateName[kRates] = {"2 BARS", "1 BAR", "1/2", "1/4", "1/4T", "1/8", "1/16"};
    static constexpr const char* kLadderName[kLadders] = {"16 BARS", "8 BARS", "4 BARS", "2 BARS", "1 BAR"};
    const uint8_t v = knobs[knob];
    switch (knob) {
        case kRate: {
            const int i = v * kRates / 128;
            return {(uint8_t)i, 0, kRateName[i]};
        }
        case kDetune: {
            if (v < kDetuneCentre) return {v, (int16_t)(v - kDetuneCentre)};
            if (v == kDetuneCentre) return {v, 0, "UNISON"};
            const int i = (v - kDetuneCentre - 1) * kLadders / (127 - kDetuneCentre),
                      at = i < kLadders ? i : kLadders - 1;
            return {(uint8_t)(kDetuneCentre + 1 + at), 0, kLadderName[at]};
        }
        case kCount: return {(uint8_t)(count(v) - 1), (int16_t)count(v)};
        default: return {(uint8_t)couplingStop(v), v};
    }
}

const WorldDesc kDesc = {
    core::unit::Fireflies,
    "Fireflies",
    {{"RATE", 64}, {"DETUNE", 44}, {"COUPLING", 42}, {"COUNT", 127}},
    cap::kWorldChannels,
    {"FLY 1", "FLY 2", "FLY 3", "FLY 4", "FLY 5", "FLY 6", "FLY 7", "FLY 8"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset,
    tick,
    face,
    kPreset,
    kPresets,
    Ear::Deaf,
    0,
    stop,
};

const WorldPreset kPreset[kPresets] = {
    {"Scattered", {64, 44, 0, 127}},
    {"Flams", {64, 44, 42, 127}},
    {"Locked", {64, 44, 77, 127}},
    {"Pendulum", {64, 96, 0, 127}},
};

}   // namespace fireflies
}   // namespace worlds
