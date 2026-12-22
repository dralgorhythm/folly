// Sandpile kernel. Integer only; the face (drawing) is in SandpileFace.cpp.
//
// The pile is an n x n square of grain counts (SIZE, 4..8). On a step the pour may drop one grain at a site
// near the centre (SITE widens it); the landing is a quiet hit on GRAIN at rank 0, which survives every
// Energy, so the world drains to the drip, never to silence. A cell of four or more is unstable; a wave
// topples every unstable cell at once (the model is Abelian, so this is exact), each giving one grain to each
// neighbour and losing the ones over the edge.
//
// HOLD 0: the pile topples as it goes, a wave every 32nd, so trickle and waves interleave.
// HOLD N bars: unstable cells are dammed until the last beat of the phrase. Once the pile holds one, later
// grains still land (and sound) but roll off the dam, so each release is the avalanche of one critical pile,
// with the model's heavy tail: most fills small, a few huge. (Kept, the phrase's grains would all topple
// together, and an Abelian pile's topplings add up, so every release would come out about the same size.) A dammed pile
// is frozen, so from the tick it goes unstable the kernel counts the release's waves on a copy, kPlanWaves a tick
// (the plan's cost is spread over the ticks before the window, never one tick's worth: issue #293). On the last
// beat the pour pauses and the kernel spreads the counted waves over the beat so the last lands before the downbeat: one wave a 16th, a 16th triplet, a 32nd, a 32nd triplet or kMinHitGap, the widest that fits;
// past kMaxHits waves, consecutive waves group into one hit. So a release never crosses the one and is never
// cut: every wave sounds. The real pile topples hit by hit, so the face falls with the sound. If the plan is not done by
// the window (a SIZE turn in the phrase's last step, HOLD turned on over an unstable pile, or a pile still unstable after
// its release) the window tick finishes it.
//
// Cells are nibbles, a row to a word, so a wave is a few word operations a row (SWAR) rather than a pass per cell. A cell
// never passes kCellMax: toppling never raises a cell of four or more, and lifts one under four to at most seven.
//
// A release hit's channel is the avalanche's size band so far (SLIP, SLIDE, SLUMP) and its rank the hit
// number (Energy picks how many waves are heard; it never changes POUR). Its loudness scales with the cells it
// toppled against the release's busiest hit, and the release's peak with its total size, so a big fill is
// louder. A fade to half across the release, and a last hit at most half the loudest, make every fill decay
// rather than cut (kernel-bounds "not clipped"). Value = the toppling front's mean column (0 = left).
//
// Deterministic at Mischief 0: the pour's timing and scattered sites hash (seed, steps since reset), and
// steps live in the state, so CYCLE restores them and loops exactly. The phrase follows the transport tick,
// so with CYCLE and HOLD the loop is their least common multiple. Mischief only throws a grain: to another drop site,
// and harder (drawn by transport tick, so each pass of a loop differs).
#include "worlds/Sandpile.h"

#include <string.h>

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace sandpile {
namespace {

constexpr int kHoldBars[] = {0, 1, 2, 4, 8};
constexpr int kHolds = sizeof(kHoldBars) / sizeof(kHoldBars[0]);

enum Purpose : uint8_t { kPurposePour = 1, kPurposeSite, kPurposeMischief, kPurposeFill };

constexpr uint8_t kTopple = 4;          // grains that make a cell unstable
constexpr int kMaxWaves = kMaxHits * 255;   // a release this long settles silently (never reached in practice)
constexpr Tick kLiveWave = cap::kTicksPerStep / 2;   // HOLD 0: one wave a 32nd
constexpr uint16_t kMaxOwedQ8 = 4 << 8;  // a paused pour owes at most this many grains
// Release spacings, widest first: 16th, 16th triplet, 32nd, 32nd triplet, the closest the host passes.
constexpr uint8_t kGaps[] = {cap::kTicksPerStep, kTicksPerBeat / 6, cap::kTicksPerStep / 2, kTicksPerBeat / 12, kMinHitGap};
static_assert(kMaxHits * kMinHitGap <= kTicksPerBeat, "a release must fit its beat");
// Size bands (cells toppled so far) for SLIP / SLIDE / SLUMP.
constexpr uint16_t kSlipMax = 4, kSlideMax = 16;
// Velocities: a grain is quiet and a little louder on a taller cell; a release peaks at kPeakBase plus half its
// size (127 at about 110 cells) and no hit is under kWaveFloor.
constexpr int kGrainBase = 22, kGrainStep = 6, kGrainTallest = 6;
constexpr int kPeakBase = 72, kWaveFloor = 20;
// MISCHIEF: each grain has this chance (of 65536) of being thrown, 37% half way up and 49% at the top: it lands on any live cell, and harder
// than one let go. Shy (WorldIn): an even 0 to 25%, and no harder.
constexpr uint32_t kShyScale = 129;
constexpr int kThrownVel = 36;
uint32_t throwQ16(const WorldIn& in) { return in.shyMischief ? in.mischief * kShyScale : in.mischief * (254u - in.mischief) * 2; }
// TENSION: grains on the pile rescaled around the critical mean (about 2.1 a cell); raw, the pile hovers within
// a few percent of one level and would read flat. Zero at kTensionLo grains a cell, full kTensionSpan above.
constexpr int kTensionLoQ4 = 30, kTensionSpanQ4 = 16;   // per cell, Q4: 1.875 .. 2.875

struct Wave { int cells, lost, cols; };

constexpr uint32_t kLo = 0x11111111u;   // bit 0 of every nibble
uint32_t liveMask(int n) { return n >= kSide ? 0xFFFFFFFFu : (1u << (4 * n)) - 1; }
int sum8(uint32_t flags) { return (int)((flags * kLo) >> 28); }   // flags on nibble bit 0s, counted (at most 8)
uint32_t unstableFlags(uint32_t v) { return ((v | v >> 1) >> 2) & kLo; }   // nibbles of four or more (bit 2 or 3)

uint8_t rowBits(uint32_t flags) {   // a row's nibble flags as a byte, cell x on bit x
    flags = (flags | flags >> 3) & 0x03030303u;
    flags = (flags | flags >> 6) & 0x000F000Fu;
    return (uint8_t)(flags | flags >> 12);
}

// Topple every unstable live cell of the pile `row` once, together. Counting (kWhere false) skips the lost grains and
// columns, which only a sounded hit needs; `fell`: the cells it toppled are added to it, for the face.
template <bool kWhere = true>
Wave wave(uint32_t* row, int n, uint8_t* fell = nullptr) {
    const uint32_t live = liveMask(n);
    uint32_t u[kSide];
    uint32_t any = 0;
    for (int r = 0; r < n; ++r) any |= u[r] = unstableFlags(row[r] & live);
    if (!any) return Wave{0, 0, 0};
    Wave w{0, kWhere ? sum8(u[0]) + sum8(u[n - 1]) : 0, 0};   // over the top and bottom edges
    for (int r = 0; r < n; ++r) {
        const uint32_t m = u[r];
        uint32_t in = ((m << 4) & live) + (m >> 4);   // from the left and right neighbours
        if (r > 0) in += u[r - 1];
        if (r < n - 1) in += u[r + 1];
        row[r] = row[r] - (m << 2) + in;
        w.cells += sum8(m);
        if (kWhere) {
            fell[r] |= rowBits(m);
            w.lost += (int)(m & 1) + (int)(m >> (4 * (n - 1)) & 1);   // over the left and right edges
            w.cols += sum8(m & 0x10101010u) + 2 * sum8(m & 0x11001100u) + 4 * sum8(m & 0x11110000u);
        }
    }
    return w;
}

bool unstable(const uint32_t* row, int n) {
    const uint32_t live = liveMask(n) & 0xCCCCCCCCu;
    for (int r = 0; r < n; ++r)
        if (row[r] & live) return true;
    return false;
}

void count(State& s) {
    const uint32_t live = liveMask(s.n);
    int g = 0, p = 0;
    for (int r = 0; r < s.n; ++r) {
        const uint32_t v = s.row[r] & live;
        const uint32_t bytes = (v & 0x0F0F0F0Fu) + (v >> 4 & 0x0F0F0F0Fu);
        g += (int)((bytes * 0x01010101u) >> 24);
        uint32_t t = v ^ (0x33333333u & live);   // zero where a live cell holds three
        t |= t >> 1;
        t |= t >> 2;
        p += sum8(~t & live & kLo);
    }
    s.grains = (uint16_t)g;
    s.primed = (uint8_t)p;
}

void settle(State& s) {
    for (int i = 0; i < kMaxWaves && wave<false>(s.row, s.n).cells; ++i) {}
    s.hitsLeft = 0;
    s.planStage = kPlanNone;
    count(s);
}

uint8_t band(uint16_t toppled) { return toppled <= kSlipMax ? kSlip : toppled <= kSlideMax ? kSlide : kSlump; }

uint8_t column(const Wave& w, int n) { return (uint8_t)(n > 1 && w.cells ? w.cols * 127 / (w.cells * (n - 1)) : 64); }

uint8_t sat8(int v) { return (uint8_t)(v > 255 ? 255 : v); }
int groupOf(int waves) { return (waves + kMaxHits - 1) / kMaxHits; }

// The release's plan, counted on a copy of the frozen pile at most `budget` waves a call: first every wave (how many,
// the busiest, the total), then, if they group, the busiest group on a fresh copy.
void startPlan(State& s) {
    memcpy(s.copy, s.row, sizeof s.copy);
    s.planWaves = s.planTotal = 0;
    s.planPeak = s.planSum = s.planIn = 0;
    s.planStage = kPlanCount;
}
void advancePlan(State& s, int budget) {
    for (; budget > 0 && s.planStage == kPlanCount; --budget) {
        const Wave w = wave<false>(s.copy, s.n);
        if (w.cells) {
            ++s.planWaves;
            s.planTotal = (uint16_t)(s.planTotal + w.cells > 65535 ? 65535 : s.planTotal + w.cells);
            if (w.cells > s.planPeak) s.planPeak = (uint8_t)w.cells;
        }
        if (!w.cells || s.planWaves >= kMaxWaves) {
            s.planStage = s.planWaves && s.planWaves < kMaxWaves && groupOf(s.planWaves) > 1 ? kPlanBusiest : kPlanReady;
            if (s.planStage == kPlanBusiest) {
                memcpy(s.copy, s.row, sizeof s.copy);
                s.planPeak = 0;
            }
        }
    }
    for (const int group = groupOf(s.planWaves); budget > 0 && s.planStage == kPlanBusiest; --budget) {
        const int cells = wave<false>(s.copy, s.n).cells;   // the copy settles after exactly planWaves waves
        s.planSum = sat8(s.planSum + cells);
        if (cells) ++s.planIn;
        if (s.planIn == group || !cells) {
            if (s.planSum > s.planPeak) s.planPeak = s.planSum;
            s.planSum = s.planIn = 0;
        }
        if (!cells) s.planStage = kPlanReady;
    }
}

struct Plan { int hits, group, peak, total; };
Plan plan(State& s) {   // the plan at the window: finished here if it is not done yet
    if (s.planStage == kPlanNone) startPlan(s);
    advancePlan(s, kMaxWaves * 2 + 2);
    s.planStage = kPlanNone;
    const int waves = s.planWaves;
    if (!waves || waves >= kMaxWaves) return Plan{0, 1, 0, s.planTotal};
    const int group = groupOf(waves);
    return Plan{(waves + group - 1) / group, group, s.planPeak, s.planTotal};
}

void emit(WorldOut& out, uint8_t ch, int vel, uint8_t value, int rank) {
    if (out.n >= out.cap) return;
    out.hits[out.n++] = WorldHit{ch, (uint8_t)(vel > 127 ? 127 : vel < 1 ? 1 : vel), value, (uint8_t)(rank < cap::kRanks ? rank : cap::kRanks - 1)};
}

// The cells just toppled join the avalanche's path at its front, and the rest of it is a wave older (a new avalanche starts clean).
void sweep(State& s, bool fresh) {
    for (int r = 0; r < kSide; ++r) {
        const uint8_t lo = fresh ? 0 : s.wakeLo[r], hi = fresh ? 0 : s.wakeHi[r];
        s.wakeLo[r] = (uint8_t)((lo ^ hi) | s.fell[r]);   // 3 to 2, 2 to 1, and 1 stays
        s.wakeHi[r] = (uint8_t)((lo & hi) | s.fell[r]);
    }
}

// One release hit: `group` waves of the real pile.
void fire(State& s, WorldOut& out) {
    Wave sum{0, 0, 0};
    memset(s.fell, 0, sizeof s.fell);
    for (int g = 0; g < s.group; ++g) {
        const Wave w = wave(s.row, s.n, s.fell);
        sum.cells += w.cells;
        sum.lost += w.lost;
        sum.cols += w.cols;
    }
    if (!sum.cells) { s.hitsLeft = 0; return; }
    if (!s.hitNo) s.load = 0;   // the dam opens: what it held lets go
    sweep(s, !s.hitNo);
    s.toppled = (uint16_t)(s.toppled + sum.cells > 65535 ? 65535 : s.toppled + sum.cells);
    s.grains = (uint16_t)(s.grains - sum.lost);
    if (!s.hitNo) s.began = band(s.toppled);
    s.dust = 0;
    // shaped by cells against the busiest hit, and faded to half across the release so it decays, never cuts
    const int fade = s.hitsLeft > 1 || s.hitNo ? 2 * (s.hitNo + s.hitsLeft - 1) : 0;   // twice the last hit's number
    int v = s.peak ? s.loud * sum.cells / s.peak : s.loud;
    if (fade) v = v * (fade - s.hitNo) / fade;
    if (v < kWaveFloor) v = kWaveFloor;
    if (s.hitNo && s.hitsLeft == 1 && v > s.top / 2) v = s.top / 2;   // the last hit: at most half the loudest
    if (v > s.top) s.top = (uint8_t)(v > 127 ? 127 : v);
    emit(out, band(s.toppled), v, column(sum, s.n), s.hitNo);
    if (s.hitNo < 255) ++s.hitNo;
}

// Does a grain fall on the pour's step `step` with `acc` owed (this step's POUR added)? One is owed, on a coin toss unless two are: the trickle keeps
// its rate, not a grid. `r` is that step's draw.
bool falls(const WorldIn& in, uint32_t step, uint32_t acc, uint32_t& r) {
    r = core::rnd(in.seed, 0, step, kPurposePour);
    return acc >= 256 && (acc >= 512 || !(r & 1));
}
uint32_t owed(uint32_t q, uint32_t acc) {   // grains owed after a step's POUR, Q8
    return acc + q > kMaxOwedQ8 ? kMaxOwedQ8 : acc + q;
}

// Where the grain of draw `r` lands, on the step at `tick`: near the centre by SITE, or anywhere when Mischief throws it (`thrown`).
uint8_t siteOf(const State& s, const WorldIn& in, uint32_t r, Tick tick, bool& thrown) {
    const int n = s.n, rad = siteRadius(in.knobs[kSite], n), centre = n / 2;
    const uint32_t site = core::nth(r, 1);
    int row = centre + (int)(site % (uint32_t)(2 * rad + 1)) - rad;
    int col = centre + (int)((site >> 16) % (uint32_t)(2 * rad + 1)) - rad;
    thrown = false;
    if (in.mischief) {
        const uint32_t m = core::rnd(in.seed, 0, tick, kPurposeMischief);
        if ((m & 0xFFFF) < throwQ16(in)) {
            const int at = (int)core::below(core::nth(m, 1), (uint32_t)(n * n));
            thrown = at / n != row || at % n != col;
            row = at / n;
            col = at % n;
        }
    }
    row = row < 0 ? 0 : row >= n ? n - 1 : row;
    col = col < 0 ? 0 : col >= n ? n - 1 : col;
    return (uint8_t)(row * kSide + col);
}

void pour(State& s, const WorldIn& in, WorldOut& out, bool dammed) {
    s.acc = (uint16_t)owed(pourQ8(in.knobs[kPour]), s.acc);
    uint32_t r;
    if (!falls(in, s.steps++, s.acc, r)) return;
    s.acc -= 256;
    if (s.load < 255) ++s.load;
    const int n = s.n;
    bool thrown;
    const uint8_t at = siteOf(s, in, r, in.tick, thrown);
    if (thrown) { out.mischiefFired = 1; s.flung = 0; }
    const int row = at / kSide, col = at % kSide;
    int v = cellAt(s, row, col);
    s.rolled = !(v < kCellMax && !(dammed && unstable(s.row, n)));
    if (!s.rolled) {
        s.row[row] += 1u << (4 * col);
        ++v;
        ++s.grains;
        s.primed = (uint8_t)(s.primed + (v == kTopple - 1) - (v == kTopple));
        if (dammed && v == kTopple) startPlan(s);   // the pile is dammed and frozen from here: count its release ahead
    }
    s.lastDrop = at;
    s.dropAge = 0;
    const int h = v < kGrainTallest ? v : kGrainTallest;
    emit(out, kGrain, kGrainBase + kGrainStep * h + (thrown && !in.shyMischief ? kThrownVel : 0), (uint8_t)(n > 1 ? col * 127 / (n - 1) : 64), 0);
}

// The hopper looks ahead: the pour's draws are its steps', so the next grain's site is known before it falls. The face moves the hopper there and
// lets the grain go in time to land on its sound. Changes no hit. Called on a step's second tick.
void aim(State& s, const WorldIn& in, Tick window, Tick phrase) {
    const uint32_t q = pourQ8(in.knobs[kPour]);
    uint32_t acc = s.acc;
    const Tick step0 = in.tick - 1;
    uint8_t at = kNoAim, wait = 0;
    for (int i = 1; i <= kAimSteps && at == kNoAim; ++i) {
        const Tick tick = step0 + (Tick)i * cap::kTicksPerStep;
        if (tick % phrase >= window) break;   // the pour rests while the dam lets go
        acc = owed(q, acc);
        uint32_t r;
        bool thrown;
        if (falls(in, s.steps + (uint32_t)i - 1, acc, r)) { at = siteOf(s, in, r, tick, thrown); wait = (uint8_t)i; }
    }
    s.aimAge = at != s.aim || s.dropAge <= 1 ? 0 : s.aimAge < 255 ? (uint8_t)(s.aimAge + 1) : s.aimAge;
    s.aim = at;
    s.aimIn = wait;
}

void reset(void* p, uint32_t seed, const uint8_t* knobs) {
    State& s = *static_cast<State*>(p);
    s = State{};
    // A pile near the critical mean, every cell stable: P(0, 1, 2, 3) = 2, 2, 5, 7 sixteenths (2.06 a cell).
    for (int i = 0; i < kCells; ++i) {
        const uint32_t h = core::rnd(seed, 0, (Tick)i, kPurposeFill) & 15;
        setCell(s, i / kSide, i % kSide, h < 2 ? 0 : h < 4 ? 1 : h < 9 ? 2 : 3);
    }
    s.n = (uint8_t)side(knobs[kSize]);
    s.dust = s.dropAge = s.flung = 255;
    s.aim = kNoAim;
    count(s);
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    const uint8_t* k = in.knobs;
    const int n = side(k[kSize]);
    if (n != s.n) {
        s.n = (uint8_t)n;
        s.planStage = kPlanNone;   // a new square: the plan starts again
        if (holdBars(k[kHold]) && unstable(s.row, n)) startPlan(s);
        count(s);
    }
    if (s.dust < 255) ++s.dust;
    if (s.dropAge < 255) ++s.dropAge;
    if (s.flung < 255) ++s.flung;
    s.sub = (uint8_t)(in.tick % cap::kTicksPerStep);

    const int hold = holdBars(k[kHold]);
    const Tick phrase = (Tick)(hold ? hold : 1) * kTicksPerBar;
    const Tick pos = in.tick % phrase;
    bool pouring = true;
    if (hold) {
        if (in.tick % kTicksPerBar == 0 && s.hitsLeft) settle(s);   // a release cut short by a knob: the pile settles, unheard
        const Tick window = phrase - kTicksPerBeat;
        if (pos < window && s.planStage != kPlanNone) advancePlan(s, kPlanWaves);   // the dam holds: count the release ahead
        if (pos == window) {
            const Plan p = plan(s);
            if (!p.hits && p.total) settle(s);
            s.hitsLeft = (uint8_t)p.hits;
            s.group = (uint8_t)p.group;
            s.gap = kGaps[0];
            for (uint8_t g : kGaps) {
                s.gap = g;
                if ((Tick)(p.hits * g) <= kTicksPerBeat) break;
            }
            s.next = (uint16_t)(window + kTicksPerBeat - p.hits * s.gap);
            s.hitNo = 0;
            s.toppled = 0;
            s.top = 0;
            s.peak = (uint8_t)(p.peak > 255 ? 255 : p.peak);
            const int loud = kPeakBase + p.total / 2;
            s.loud = (uint8_t)(loud > 127 ? 127 : loud);
        }
        if (s.hitsLeft && pos == s.next) {
            fire(s, out);
            if (s.hitsLeft && --s.hitsLeft) s.next = (uint16_t)(s.next + s.gap);
            count(s);
        }
        pouring = pos < window;
    } else {
        s.hitsLeft = 0;
        s.planStage = kPlanNone;
        if (in.tick % kLiveWave == 0) {
            uint8_t fell[kSide] = {};
            Wave w = wave(s.row, s.n, fell);
            if (w.cells) {
                memcpy(s.fell, fell, sizeof s.fell);
                sweep(s, !s.toppled);
                if (!s.toppled) s.hitNo = 0;
                s.toppled = (uint16_t)(s.toppled + w.cells);
                s.grains = (uint16_t)(s.grains - w.lost);
                if (!s.hitNo) s.began = band(s.toppled);
                s.dust = 0;
                const int loud = kPeakBase + s.toppled / 2;
                emit(out, band(s.toppled), loud * w.cells / (w.cells + 2) + kWaveFloor, column(w, s.n), s.hitNo);
                if (s.hitNo < 255) ++s.hitNo;
                count(s);
            } else {
                if (s.toppled) s.load = 0;   // the avalanche is over
                s.toppled = 0;
            }
        }
    }
    if (pouring && in.tick % cap::kTicksPerStep == 0) pour(s, in, out, hold != 0);
    if (in.tick % cap::kTicksPerStep == 1) aim(s, in, hold ? phrase - kTicksPerBeat : phrase, phrase);   // the tick after, so no tick does both

    // Readings. Tension: half the load (grains fallen since the dam last opened, full at a phrase's worth of
    // pour), half the grains on the pile rescaled around the critical mean. Phase: where the phrase is (a bar
    // with HOLD 0). Spread: the share of the pile one grain from toppling.
    const int cells = s.n * s.n;
    const int lo = cells * kTensionLoQ4 / 16, span = cells * kTensionSpanQ4 / 16;
    const int expect = (int)(pourQ8(k[kPour]) * (phrase / cap::kTicksPerStep) >> 8);
    int pile = ((int)s.grains - lo) * 32768 / span;
    pile = pile < 0 ? 0 : pile > 32768 ? 32768 : pile;
    const int load = expect ? (s.load >= expect ? 32767 : s.load * 32767 / expect) : 0;
    const int t = pile + load;
    out.readings[0] = (uint16_t)(t < 0 ? 0 : t > 65535 ? 65535 : t);
    out.readings[1] = (uint16_t)((uint64_t)pos * 65536 / phrase);
    out.readings[2] = (uint16_t)(s.primed * 65535 / cells);
}

}   // namespace

uint32_t pourQ8(uint8_t p) { return p * 256u / 127; }
int siteRadius(uint8_t s, int n) { return s * (n / 2) / 127; }
int side(uint8_t z) { return 4 + z * (kSide - 4 + 1) / 128; }
int holdBars(uint8_t h) {
    return kHoldBars[h * kHolds / 128];
}

void draw(const void* st, gfx::Canvas& c, WorldRect area, uint32_t accent);   // SandpileFace.cpp
void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);                // SandpileFace.cpp too (the WORLD page, U04)

// What the hand steps through (World.h KnobStop).
DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kHoldName[kHolds] = {"OFF", "1 BAR", "2 BARS", "4 BARS", "8 BARS"};
    const uint8_t v = knobs[knob];
    switch (knob) {
        case kSite: { const int r = siteRadius(v, side(knobs[kSize])); return {(uint8_t)r, (int16_t)r}; }
        case kSize: return {(uint8_t)(side(v) - side(0)), (int16_t)side(v)};
        case kHold: { const int i = v * kHolds / 128; return {(uint8_t)i, 0, kHoldName[i]}; }
        default: return {v, v};
    }
}

const WorldDesc kDesc = {
    core::unit::Sandpile, "Sandpile",
    {{"POUR", 40}, {"SITE", 96}, {"SIZE", 127}, {"HOLD", 80}},
    kChannels,
    {"GRAIN", "SLIP", "SLIDE", "SLUMP"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset, tick, draw, face,
    kPreset, kPresets,
    Ear::Deaf, 0, stop,
};

const WorldPreset kPreset[kPresets] = {
    {"Fill writer", {40, 96, 127, 80}},   // 8 x 8, about 4 grains a bar within 3 cells of the centre, a fill every 4 bars
    {"Scree", {64, 127, 100, 60}},        // 7 x 7, scattered and faster, a fill every 2 bars
    {"Landslide", {28, 0, 127, 110}},     // 8 x 8 on the centre, slow, dammed for 8 bars: rare, big
    {"Drip", {36, 48, 127, 0}},           // no dam: grains and waves interleave as they fall
};

}   // namespace sandpile
}   // namespace worlds
