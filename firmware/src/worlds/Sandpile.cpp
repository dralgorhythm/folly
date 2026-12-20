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
// together, and an Abelian pile's topplings add up, so every release would come out about the same size.) On that beat the pour pauses,
// the kernel counts the release's waves on a copy and spreads them over the beat so the last lands before the
// downbeat: one wave a 16th, a 16th triplet, a 32nd, a 32nd triplet or kMinHitGap, the widest that fits;
// past kMaxHits waves, consecutive waves group into one hit. So a release never crosses the one and is never
// cut: every wave sounds. The real pile topples hit by hit, so the face falls with the sound.
//
// A release hit's channel is the avalanche's size band so far (SLIP, SLIDE, SLUMP) and its rank the hit
// number (Energy picks how many waves are heard; it never changes POUR). Its loudness scales with the cells it
// toppled against the release's busiest hit, and the release's peak with its total size, so a big fill is
// louder. A fade to half across the release, and a last hit at most half the loudest, make every fill decay
// rather than cut (kernel-bounds "not clipped"). Value = the toppling front's mean column (0 = left).
//
// Deterministic at Mischief 0: the pour's timing and scattered sites hash (seed, steps since reset), and
// steps live in the state, so CYCLE restores them and loops exactly. The phrase follows the transport tick,
// so with CYCLE and HOLD the loop is their least common multiple. Mischief only moves a grain's drop site
// (drawn by transport tick, so each pass of a loop differs).
#include "worlds/Sandpile.h"

#include <string.h>

#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace sandpile {
namespace {

enum Purpose : uint8_t { kPurposePour = 1, kPurposeSite, kPurposeMischief, kPurposeFill };

constexpr uint8_t kTopple = 4;          // grains that make a cell unstable
constexpr uint8_t kCellMax = 250;       // a dammed cell stops taking grains here (uint8 headroom for a wave's +4)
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
// MISCHIEF: each grain has mischief * 129 / 65536 chance (25% at the top) of landing on any live cell.
constexpr uint32_t kMischiefScale = 129;
// TENSION: grains on the pile rescaled around the critical mean (about 2.1 a cell); raw, the pile hovers within
// a few percent of one level and would read flat. Zero at kTensionLo grains a cell, full kTensionSpan above.
constexpr int kTensionLoQ4 = 30, kTensionSpanQ4 = 16;   // per cell, Q4: 1.875 .. 2.875

struct Wave { int cells, lost, cols; };

// Topple every unstable live cell of `c` once, together.
Wave wave(uint8_t* c, int n) {
    uint8_t list[kCells];
    int k = 0;
    for (int r = 0; r < n; ++r)
        for (int x = 0; x < n; ++x)
            if (c[r * kSide + x] >= kTopple) list[k++] = (uint8_t)(r * kSide + x);
    Wave w{k, 0, 0};
    for (int i = 0; i < k; ++i) {
        const int at = list[i], r = at / kSide, x = at % kSide;
        c[at] -= kTopple;
        w.cols += x;
        if (r > 0) ++c[at - kSide]; else ++w.lost;
        if (r < n - 1) ++c[at + kSide]; else ++w.lost;
        if (x > 0) ++c[at - 1]; else ++w.lost;
        if (x < n - 1) ++c[at + 1]; else ++w.lost;
    }
    return w;
}

void count(State& s) {
    int g = 0, p = 0;
    for (int r = 0; r < s.n; ++r)
        for (int x = 0; x < s.n; ++x) {
            const uint8_t v = s.cell[r * kSide + x];
            g += v;
            p += v == kTopple - 1;
        }
    s.grains = (uint16_t)g;
    s.primed = (uint8_t)p;
}

void settle(State& s) {
    for (int i = 0; i < kMaxWaves && wave(s.cell, s.n).cells; ++i) {}
    s.hitsLeft = 0;
    count(s);
}

uint8_t band(uint16_t toppled) { return toppled <= kSlipMax ? kSlip : toppled <= kSlideMax ? kSlide : kSlump; }

uint8_t column(const Wave& w, int n) { return (uint8_t)(n > 1 && w.cells ? w.cols * 127 / (w.cells * (n - 1)) : 64); }

// The release's plan, counted on a copy: hits, waves per hit, and the busiest hit and total size (for loudness).
struct Plan { int hits, group, peak, total; };
Plan plan(const State& s) {
    uint8_t c[kCells];
    memcpy(c, s.cell, sizeof c);
    int waves = 0, total = 0, peak = 0;
    for (Wave w; waves < kMaxWaves && (w = wave(c, s.n)).cells; ++waves) {
        total += w.cells;
        if (w.cells > peak) peak = w.cells;
    }
    if (!waves || waves >= kMaxWaves) return Plan{0, 1, 0, total};
    const int group = (waves + kMaxHits - 1) / kMaxHits;
    if (group > 1) {   // the busiest grouped hit, on a second copy
        memcpy(c, s.cell, sizeof c);
        peak = 0;
        for (int h = 0, left = waves; left > 0; ++h) {
            int sum = 0;
            for (int g = 0; g < group && left > 0; ++g, --left) sum += wave(c, s.n).cells;
            if (sum > peak) peak = sum;
        }
    }
    return Plan{(waves + group - 1) / group, group, peak, total};
}

void emit(WorldOut& out, uint8_t ch, int vel, uint8_t value, int rank) {
    if (out.n >= out.cap) return;
    out.hits[out.n++] = WorldHit{ch, (uint8_t)(vel > 127 ? 127 : vel < 1 ? 1 : vel), value, (uint8_t)(rank < cap::kRanks ? rank : cap::kRanks - 1)};
}

// One release hit: `group` waves of the real pile.
void fire(State& s, WorldOut& out) {
    Wave sum{0, 0, 0};
    for (int g = 0; g < s.group; ++g) {
        const Wave w = wave(s.cell, s.n);
        sum.cells += w.cells;
        sum.lost += w.lost;
        sum.cols += w.cols;
    }
    if (!sum.cells) { s.hitsLeft = 0; return; }
    if (!s.hitNo) s.load = 0;   // the dam opens: what it held lets go
    s.toppled = (uint16_t)(s.toppled + sum.cells > 65535 ? 65535 : s.toppled + sum.cells);
    s.grains = (uint16_t)(s.grains - sum.lost);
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

bool unstable(const State& s) {
    for (int r = 0; r < s.n; ++r)
        for (int x = 0; x < s.n; ++x)
            if (s.cell[r * kSide + x] >= kTopple) return true;
    return false;
}

void pour(State& s, const WorldIn& in, WorldOut& out, bool dammed) {
    const uint8_t* k = in.knobs;
    const uint32_t q = pourQ8(k[kPour]);
    s.acc = (uint16_t)(s.acc + q > kMaxOwedQ8 ? kMaxOwedQ8 : s.acc + q);
    const uint32_t r = core::rnd(in.seed, 0, s.steps++, kPurposePour);
    // A grain falls when one is owed, on a coin toss unless two are: the trickle keeps its rate, not a grid.
    if (s.acc < 256 || (s.acc < 512 && (r & 1))) return;
    s.acc -= 256;
    if (s.load < 255) ++s.load;
    const int n = s.n, rad = siteRadius(k[kSite], n), centre = n / 2;
    const uint32_t site = core::nth(r, 1);
    int row = centre + (int)(site % (uint32_t)(2 * rad + 1)) - rad;
    int col = centre + (int)((site >> 16) % (uint32_t)(2 * rad + 1)) - rad;
    if (in.mischief) {
        const uint32_t m = core::rnd(in.seed, 0, in.tick, kPurposeMischief);
        if ((m & 0xFFFF) < in.mischief * kMischiefScale) {
            const int at = (int)core::below(core::nth(m, 1), (uint32_t)(n * n));
            if (at / n != row || at % n != col) out.mischiefFired = 1;
            row = at / n;
            col = at % n;
        }
    }
    row = row < 0 ? 0 : row >= n ? n - 1 : row;
    col = col < 0 ? 0 : col >= n ? n - 1 : col;
    const int at = row * kSide + col;
    if (s.cell[at] < kCellMax && !(dammed && unstable(s))) {
        ++s.cell[at];
        ++s.grains;
        s.primed = (uint8_t)(s.primed + (s.cell[at] == kTopple - 1) - (s.cell[at] == kTopple));
    }
    s.lastDrop = (uint8_t)at;
    const int h = s.cell[at] < kGrainTallest ? s.cell[at] : kGrainTallest;
    emit(out, kGrain, kGrainBase + kGrainStep * h, (uint8_t)(n > 1 ? col * 127 / (n - 1) : 64), 0);
}

void reset(void* p, uint32_t seed, const uint8_t* knobs) {
    State& s = *static_cast<State*>(p);
    s = State{};
    // A pile near the critical mean, every cell stable: P(0, 1, 2, 3) = 2, 2, 5, 7 sixteenths (2.06 a cell).
    for (int i = 0; i < kCells; ++i) {
        const uint32_t h = core::rnd(seed, 0, (Tick)i, kPurposeFill) & 15;
        s.cell[i] = (uint8_t)(h < 2 ? 0 : h < 4 ? 1 : h < 9 ? 2 : 3);
    }
    s.n = (uint8_t)side(knobs[kSize]);
    s.dust = 255;
    count(s);
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    const uint8_t* k = in.knobs;
    const int n = side(k[kSize]);
    if (n != s.n) {
        s.n = (uint8_t)n;
        count(s);
    }
    if (s.dust < 255) ++s.dust;

    const int hold = holdBars(k[kHold]);
    const Tick phrase = (Tick)(hold ? hold : 1) * kTicksPerBar;
    const Tick pos = in.tick % phrase;
    bool pouring = true;
    if (hold) {
        if (in.tick % kTicksPerBar == 0 && s.hitsLeft) settle(s);   // a release cut short by a knob: the pile settles, unheard
        const Tick window = phrase - kTicksPerBeat;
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
        if (in.tick % kLiveWave == 0) {
            Wave w = wave(s.cell, s.n);
            if (w.cells) {
                if (!s.toppled) s.hitNo = 0;
                s.toppled = (uint16_t)(s.toppled + w.cells);
                s.grains = (uint16_t)(s.grains - w.lost);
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
    constexpr int kBars[] = {0, 1, 2, 4, 8};
    return kBars[h * (int)(sizeof(kBars) / sizeof(kBars[0])) / 128];
}

void draw(const void* st, gfx::Canvas& c, WorldRect area, uint32_t accent);   // SandpileFace.cpp

const WorldDesc kDesc = {
    core::unit::Sandpile, "Sandpile",
    {{"POUR", 40}, {"SITE", 96}, {"SIZE", 127}, {"HOLD", 80}},
    kChannels,
    {"GRAIN", "SLIP", "SLIDE", "SLUMP"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset, tick, draw,
};

const WorldPreset kPreset[kPresets] = {
    {"Fill writer", {40, 96, 127, 80}},   // 8 x 8, about 4 grains a bar within 3 cells of the centre, a fill every 4 bars
    {"Scree", {64, 127, 100, 60}},        // 7 x 7, scattered and faster, a fill every 2 bars
    {"Landslide", {28, 0, 127, 110}},     // 8 x 8 on the centre, slow, dammed for 8 bars: rare, big
    {"Drip", {36, 48, 127, 0}},           // no dam: grains and waves interleave as they fall
};

}   // namespace sandpile
}   // namespace worlds
