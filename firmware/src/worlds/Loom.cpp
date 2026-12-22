// Loom kernel. Integer only; the faces (drawings) are in LoomFace.cpp.
//
// The draft, in the weaver's three tables (audit 03 §3.7), each generated from a knob:
//   threading  warp w -> shaft (w * SHIFT) mod S          SHIFT 1 is a straight draw; 0 threads every warp on one shaft
//   treadling  pick p -> treadle, straight or turning     REPEAT: straight, or up REPEAT treadles and back (a point draw)
//   tie-up     treadle t lifts shafts b, b-1, .. b-FLOAT+1, b = t * step mod S (step 1 twill, 2-3 satin)
// so the cloth is cloth[p][w] = rank(p, w) < FLOAT, rank = (b - shaft) mod S. The tie-ups nest by construction
// (FLOAT d lifts a subset of what d + 1 lifts), and rank is the warp's place in that order: rank 0 is the crossing
// point of a twill (the first pick of its float) and the satin's lone interlacing. Hits carry it, so Energy thins
// a float from its tail and SHIFT + FILL leaves the bare crossings, never silence.
//
// One pick a 16th. The shuttle crosses warp positions 0..7 over kFlight ticks, left to right on even picks and back
// on odd ones: a pick is a strum whose order turns each 16th. Velocity falls along the float (the crossing is the
// beat of the comb); value is the float so far, so a LISTEN on it opens up as a thread stays over.
//
// At Mischief 0 the hits are a function of (knobs, pick) only: the cloth repeats every period(d) picks exactly, and
// CYCLE loops exactly. Mischief is thread errors, drawn by tick: a lifted warp breaks for the pick (silent), or a
// sunk warp is caught up by mistake (a soft ghost).
#include "worlds/Loom.h"

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace loom {
namespace {

enum Purpose : uint8_t { kPurposeMischief = 1 };

struct WeaveRow { uint8_t shafts, step, pair; };   // step: the tie-up's walk (1 twill, 2-3 satin); pair: warps and picks go in twos (basket)
constexpr WeaveRow kRow[kWeaves] = {
    {2, 1, 0},   // PLAIN: over, under
    {2, 1, 1},   // BASKET: two over, two under, warps paired
    {3, 1, 0},   // TWILL 3: a 3-pick canon (three against the bar)
    {4, 1, 0},   // TWILL 4
    {5, 2, 0},   // SATIN 5: crossings scattered two apart: x..x. loops of 5
    {6, 1, 0},   // TWILL 6
    {7, 3, 0},   // SATIN 7
    {8, 3, 0},   // SATIN 8
};
constexpr int kShiftSteps = 8;      // SHIFT detents: threading step 0..7
constexpr int kRepeatSteps = kRepeatMax - kRepeatMin + 2;   // REPEAT detents: turn after kRepeatMin..kRepeatMax treadles, then straight

// A float's dynamics: the crossing is struck by the comb, the rest of the float rides under it.
constexpr uint8_t kVel[cap::kRanks] = {112, 90, 74, 62};
constexpr uint8_t kGhostVel = 56;   // a warp caught up by mistake: under every crossing, and heard unless Energy is down at BREAK
constexpr uint8_t kGhostRank = 1;

// MISCHIEF: each warp on each pick has this chance (of 65536) of a thread error: 8% half way up, 11% at the top, about one warp a pick across the
// eight, never the whole cloth. On a beat a thread is only ever caught up, never broken, so the beat stays.
// Shy (WorldIn): an even 0 to 9.3%, a softer ghost at the thinnest rank, and the beat can break.
constexpr uint32_t kShyScale = 48;
constexpr uint8_t kShyGhostVel = 44;
uint32_t errorQ16(const WorldIn& in) { return in.shyMischief ? in.mischief * kShyScale : in.mischief * (254u - in.mischief) * 7 / 16; }

constexpr int kValueRun = 7;
constexpr int kTensionFull = cap::kStepsPerBeat;   // a float as long as a beat reads full TENSION        // a float this long (in picks after its crossing) reads value 127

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

    // A new pick on each 16th: the draft says which warps lift, the run counters follow, thread errors land.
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
            if (!in.shyMischief && in.tick % kTicksPerBeat == 0) s.slipped &= (uint8_t)~up;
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

    // The shuttle: each lifted warp sounds as it is crossed.
    for (int w = 0; w < kWarps; ++w) {
        const uint8_t bit = (uint8_t)(1u << w);
        if (!(s.lifted & bit) || (s.sounded & bit) || crossAt(s.pick, w) != at) continue;
        s.sounded |= bit;
        if (out.n >= out.cap) continue;
        const bool ghost = s.slipped & bit;
        const int rk = ghost ? (in.shyMischief ? cap::kRanks - 1 : (int)kGhostRank) : rankAt(s.d, s.pick, w);
        const uint8_t rank = (uint8_t)(rk < cap::kRanks ? rk : cap::kRanks - 1);
        const int run = s.run[w] < kValueRun ? s.run[w] : kValueRun;
        out.hits[out.n++] = WorldHit{(uint8_t)w, ghost ? (in.shyMischief ? kShyGhostVel : kGhostVel) : kVel[rank], (uint8_t)(run * 127 / kValueRun), rank};
    }

    // Readings. Tension: the longest float now over, full at a beat (a twill's FLOAT, a herringbone's turn, a skipped thread's
    // float). Phase: the pick in the draft's repeat. Spread: the share of warps up.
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

void draw(const void* st, gfx::Canvas& c, WorldRect area, uint32_t accent);   // LoomFace.cpp
void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);                 // LoomFace.cpp

// What the hand steps through (World.h KnobStop).
DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kWeaveName[kWeaves] = {"PLAIN", "BASKET", "TWILL 3", "TWILL 4", "SATIN 5", "TWILL 6", "SATIN 7", "SATIN 8"};
    const Draft d = decode(knobs);
    switch (knob) {
        case kWeave: return {d.weave, 0, kWeaveName[d.weave]};
        case kShift: return {d.shift, d.shift};
        case kRepeat:
            if (shafts(d.weave) == 2 || !d.repeat) return {(uint8_t)(shafts(d.weave) == 2 ? 0 : kRepeatSteps - 1), 0, "STRAIGHT"};   // on two shafts, turning back is going on
            return {(uint8_t)(d.repeat - kRepeatMin), d.repeat};
        default: return {(uint8_t)(d.depth - 1), d.depth};
    }
}

// Knob values sit mid-detent: WEAVE 8 detents of 16, SHIFT 8 of 16, REPEAT 9 of ~14 (the top one straight), FLOAT
// spread over the weave's shafts.
const WorldDesc kDesc = {
    core::unit::Loom, "Loom",
    {{"WEAVE", 56}, {"SHIFT", 24}, {"REPEAT", 35}, {"FLOAT", 64}},
    kWarps,
    {"WARP 1", "WARP 2", "WARP 3", "WARP 4", "WARP 5", "WARP 6", "WARP 7", "WARP 8"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset, tick, draw, face,
    kPreset, kPresets,
    Ear::Deaf, 0, stop,
};

const WorldPreset kPreset[kPresets] = {
    {"Herringbone", {56, 24, 35, 64}},    // twill 4, 2 up 2 down, turning every 4 treadles: a 6-pick zigzag drifting over the bar
    {"Tabby", {8, 24, 127, 0}},           // plain weave: over, under; odd and even warps trade 16ths, a shaker across the kit
    {"Satin", {72, 24, 127, 48}},         // satin 5, two up: each warp x..x. against 16, the crossings scattered
    {"Homespun", {40, 24, 127, 0}},       // twill 3, one up: a lone thread walking the kit in threes
};

}   // namespace loom
}   // namespace worlds
