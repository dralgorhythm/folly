// Aftershock groove bounds, committed before the kernel. Aftershock is not in the demo set, so the demo
// deputy set none in research/kernel-bounds.md; these are S09's, drawn from audit 03 §3.4 and §3.9, and
// sent to the demo deputy with the PR. A preset that sounds right but breaks one goes back to the deputy,
// never a wider number here.
//
// Shape runs: one main shock at velocity 127, Mischief 0, 4 bars, the preset's knobs, one roll at a time.
// Groove runs: the fixture input (a shock on the one of every bar, 127 and 100 alternating) for
// 3 seeds x 16 bars. Ticks: 24 a step, 96 a beat, 384 a bar.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16, kShapeBars = 4;

// Every preset: each echo is quieter than the one before (and than the shock); the first echo is on
// channel 0 at rank 0; no two hits of a channel closer than cap::kTicksPerStep / kHitsPerChannelPerStep
// (6 ticks), so the host never drops a hit of one roll.
constexpr int kMinSameChannelGap = 6;

// Echo corridor: WIDTH an 8th, POSITION centre, DRIFT centre. Every gap is the width, exactly.
constexpr int kCorridorGap = 48;
constexpr int kCorridorEchoesMin = 6, kCorridorEchoesMax = 16;

// Shuffle: POSITION off centre, DRIFT centre. Gaps alternate long, short; a pair sums to twice the
// width (within a tick of rounding) and long is about twice short (a triplet swing).
constexpr int kShuffleWidth = 24;
constexpr int kShufflePairTol = 1;
constexpr int kShuffleRatioTol = 4;   // |long - 2 short| in ticks
constexpr int kShuffleEchoesMin = 6;

// Dropped ball: DRIFT closing. Gaps never grow, the roll accelerates to its end (the walls meet) inside
// two bars, its last gap is a roll (<= half a step) but never under the per-step cap.
constexpr int kBallEchoesMin = 8;
constexpr int kBallEndBars = 2;
constexpr int kBallLastGapMax = 12;

// Seismic: DRIFT opening (the Omori curve). Gaps never shrink, the last is at least 4x the first, and
// the rate falls: echoes in bar 1 >= 2x those in bar 2 >= those in bar 3.
constexpr int kSeismicGrowth = 4;
constexpr int kSeismicEchoesMin = 8;

// Groove runs: hits a bar, whole world, bars 2 to 16 (after the first roll has built up).
constexpr int kGrooveHitsMin = 3, kGrooveHitsMax = 24;

// Added by the demo deputy on review (2026-12-19), confirmed with the rest:
// Mischief never outshouts the shock: at any Mischief up to 127 no echo is louder than its shock, and a
// roll has at most this many times its hits at Mischief 0.
constexpr int kMischiefHitsFactor = 2;
// Every roll ends: at Mischief 0 every roll is silent within this many bars of its shock, for every preset
// at both extremes of DRIFT (an opening corridor must decay, not drone).
constexpr int kRollEndBars = 4;
// Dense input stays tidy: a shock on every 16th (a hat lane fed in) keeps the host's drops at 0, hits a
// bar inside these, and every channel at kMinSameChannelGap or more.
constexpr int kDenseHitsMin = 3, kDenseHitsMax = 64;

// Readings: Tension rises within one tick of a shock and is 0 once every roll has ended.

}   // namespace bounds
