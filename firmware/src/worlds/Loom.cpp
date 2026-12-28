// Loom kernel: a weaver's draft, one pick a 16th. LoomFace.cpp draws it.
//
//   threading  warp w -> shaft (w * SHIFT) mod S      SHIFT 1 is a straight draw, 0 puts every warp on one shaft
//   treadling  pick p -> treadle                      straight, or up REPEAT treadles and back
//   tie-up     rank = (treadle * step - shaft) mod S; the warp is up when rank < FLOAT
// Rank 0 is the crossing, the start of a float, so Energy thins floats from their tail and never to silence.
//
// The shuttle crosses the warps over kFlight ticks, left to right on even picks and back on odd ones. Velocity falls
// along the float; value rises with it. At Mischief 0 the cloth repeats every period(d) picks exactly. Mischief breaks
// a lifted warp for a pick (silent) or catches up a sunk one (a soft ghost).
#include "worlds/Loom.h"

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace loom {
namespace {

enum Purpose : uint8_t { kPurposeMischief = 1 };

// step: the tie-up's walk (1 twill, 2-3 satin); pair: warps and picks go in twos
struct WeaveRow {
    uint8_t shafts, step, pair;
};
constexpr WeaveRow kRow[kWeaves] = {
    {2, 1, 0},   // over, under
    {2, 1, 1},   // two over, two under
    {3, 1, 0},   // three against the bar
    {4, 1, 0},   // TWILL 4
    {5, 2, 0},   // crossings two apart, loops of 5
    {6, 1, 0},   // TWILL 6
    {7, 3, 0},   // SATIN 7
    {8, 3, 0},   // SATIN 8
};
constexpr int kShiftSteps = 8;
constexpr int kRepeatSteps = kRepeatMax - kRepeatMin + 2;   // turn after kRepeatMin..kRepeatMax treadles, then straight

// By rank: the crossing is loudest
constexpr uint8_t kVel[cap::kRanks] = {112, 90, 74, 62};
constexpr uint8_t kGhostVel = 56;   // quieter than every crossing
constexpr uint8_t kGhostRank = 1;

// MISCHIEF: the chance (of 65536) of an error per warp and pick: 8% half way up, 11% at the top. On a beat a thread is
// only ever caught up, never broken, so the beat stays.
uint32_t errorQ16(const WorldIn& in) { return in.mischief * (254u - in.mischief) * 7 / 16; }

constexpr int kValueRun = 7;   // a float this long (picks after its crossing) reads value 127
constexpr int kTensionFull = cap::kStepsPerBeat;   // a float as long as a beat reads full TENSION

int treadle(const Draft& d, uint32_t p) {
    if (!d.repeat) return (int)(p % kRow[d.weave].shafts);
    const uint32_t m = 2u * (d.repeat - 1u);
    const uint32_t q = p % m;
    return (int)(q < d.repeat ? q : m - q);
}

void reset(void* p, uint32_t, const uint8_t* knobs) {
    State& s = *static_cast<State*>(p);
    s = State{};
    s.d = decode(knobs);
    s.sinceSlip = 255;
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    s.d = decode(in.knobs);
    if (s.sinceSlip < 255) ++s.sinceSlip;
    const Tick at = in.tick % cap::kTicksPerStep;
    s.sub = (uint8_t)at;

    if (at == 0) {
        if (s.begun) ++s.pick;
        s.begun = 1;
        uint8_t up = liftedAt(s.d, s.pick);
        s.slipped = 0;
        if (in.mischief) {
            const uint32_t chance = errorQ16(in);
            for (int w = 0; w < kWarps; ++w) {
                const uint32_t r = core::rnd(in.seed, (uint8_t)w, in.tick, kPurposeMischief);
                if ((r & 0xFFFF) < chance) s.slipped |= (uint8_t)(1u << w);
            }
            if (in.tick % kTicksPerBeat == 0) s.slipped &= (uint8_t)~up;
            if (s.slipped) {
                up ^= s.slipped;
                out.mischiefFired = 1;
                s.sinceSlip = 0;
            }
        }
        for (int w = 0; w < kWarps; ++w) {
            const bool still = (up >> w & 1) && (s.lifted >> w & 1);
            s.run[w] = still ? (uint8_t)(s.run[w] < 255 ? s.run[w] + 1 : 255) : 0;
        }
        s.lifted = up;
        s.sounded = 0;
        s.cloth[s.pick % kRowsShown] = up;
    }

    for (int w = 0; w < kWarps; ++w) {
        const uint8_t bit = (uint8_t)(1u << w);
        if (!(s.lifted & bit) || (s.sounded & bit) || crossAt(s.pick, w) != at) continue;
        s.sounded |= bit;
        if (out.n >= out.cap) continue;
        const bool ghost = s.slipped & bit;
        const int rk = ghost ? (int)kGhostRank : rankAt(s.d, s.pick, w);
        const uint8_t rank = (uint8_t)(rk < cap::kRanks ? rk : cap::kRanks - 1);
        const int run = s.run[w] < kValueRun ? s.run[w] : kValueRun;
        out.hits[out.n++] =
            WorldHit{(uint8_t)w, ghost ? kGhostVel : kVel[rank], (uint8_t)(run * 127 / kValueRun), rank};
    }

    // TENSION: the longest float now up, full at a beat. PHASE: the pick in the draft's repeat. SPREAD: the share of
    // warps up.
    int longest = 0;
    for (int w = 0; w < kWarps; ++w)
        if ((s.lifted >> w & 1) && s.run[w] + 1 > longest) longest = s.run[w] + 1;
    out.readings[0] = (uint16_t)(longest >= kTensionFull ? 65535 : longest * 65535 / kTensionFull);
    const uint32_t per = (uint32_t)period(s.d);
    out.readings[1] = (uint16_t)((s.pick % per) * 65536 / per);
    out.readings[2] = (uint16_t)(__builtin_popcount(s.lifted) * 65535 / kWarps);
}

}   // namespace

int shafts(uint8_t weave) { return kRow[weave < kWeaves ? weave : (uint8_t)kTwill4].shafts; }

Draft decode(const uint8_t* k) {
    Draft d;
    d.weave = (uint8_t)(k[kWeave] * kWeaves / 128);
    d.shift = (uint8_t)(k[kShift] * kShiftSteps / 128);
    const int r = k[kRepeat] * kRepeatSteps / 128;
    d.repeat = (uint8_t)(r < kRepeatSteps - 1 ? r + kRepeatMin : 0);
    const int sh = kRow[d.weave].shafts;
    d.depth = (uint8_t)(1 + k[kFloat] * (sh - 1) / 128);
    return d;
}

int period(const Draft& d) {
    const int p = d.repeat ? 2 * (d.repeat - 1) : kRow[d.weave].shafts;
    return kRow[d.weave].pair ? 2 * p : p;
}

int rankAt(const Draft& d, uint32_t pick, int warp) {
    const WeaveRow& row = kRow[d.weave < kWeaves ? d.weave : (uint8_t)kTwill4];
    const int sh = row.shafts;
    const uint32_t p = row.pair ? pick / 2 : pick;
    const int w = row.pair ? warp / 2 : warp;
    const int base = treadle(d, p) % sh * row.step % sh;
    const int shaft = w * d.shift % sh;
    return (base - shaft + sh) % sh;
}

uint8_t liftedAt(const Draft& d, uint32_t pick) {
    uint8_t up = 0;
    for (int w = 0; w < kWarps; ++w)
        if (rankAt(d, pick, w) < d.depth) up |= (uint8_t)(1u << w);
    return up;
}

Tick crossAt(uint32_t pick, int warp) {
    const int pos = pick & 1 ? kWarps - 1 - warp : warp;
    return (Tick)(pos * (int)kFlight / (kWarps - 1));
}

void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);

DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kWeaveName[kWeaves] = {"PLAIN",   "BASKET",  "TWILL 3", "TWILL 4",
                                                        "SATIN 5", "TWILL 6", "SATIN 7", "SATIN 8"};
    const Draft d = decode(knobs);
    switch (knob) {
        case kWeave: return {d.weave, 0, kWeaveName[d.weave]};
        case kShift: return {d.shift, d.shift};
        case kRepeat:
            // on two shafts, turning back is going on
            if (shafts(d.weave) == 2 || !d.repeat)
                return {(uint8_t)(shafts(d.weave) == 2 ? 0 : kRepeatSteps - 1), 0, "STRAIGHT"};
            return {(uint8_t)(d.repeat - kRepeatMin), d.repeat};
        default: return {(uint8_t)(d.depth - 1), d.depth};
    }
}

// Knob values sit mid-detent.
const WorldDesc kDesc = {
    core::unit::Loom,
    "Loom",
    {{"WEAVE", 56}, {"SHIFT", 24}, {"REPEAT", 35}, {"FLOAT", 64}},
    kWarps,
    {"WARP 1", "WARP 2", "WARP 3", "WARP 4", "WARP 5", "WARP 6", "WARP 7", "WARP 8"},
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
    {"Herringbone", {56, 24, 35, 64}},   // twill 4 that turns every 4 treadles: a 6-pick zigzag over the bar
    {"Tabby", {8, 24, 127, 0}},   // odd and even warps trade 16ths
    {"Satin", {72, 24, 127, 48}},   // each warp x..x. against 16
    {"Homespun", {40, 24, 127, 0}},   // a lone thread walks the kit in threes
};

}   // namespace loom
}   // namespace worlds
