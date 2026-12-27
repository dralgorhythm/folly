// A preset that breaks a bound is changed; the number is never widened.
// Shape runs: one shock at velocity 127, Mischief 0, 4 bars. Groove runs: a shock on the one of every bar, 127 and 100
// alternating, 3 seeds x 16 bars. In ticks: 24 a step, 96 a beat.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16, kShapeBars = 4;

// Every preset: each echo quieter than the last, the first on channel 0 at rank 0. The gap is kTicksPerStep /
// kHitsPerChannelPerStep, so the host never drops a hit of one roll.
constexpr int kMinSameChannelGap = 6;

// Echo corridor: every gap is WIDTH, an 8th.
constexpr int kCorridorGap = 48;
constexpr int kCorridorEchoesMin = 6, kCorridorEchoesMax = 16;

// Shuffle: gaps alternate long, short; a pair sums to twice the width, long about twice short.
constexpr int kShuffleWidth = 24;
constexpr int kShufflePairTol = 1;
constexpr int kShuffleRatioTol = 4;   // |long - 2 short| in ticks
constexpr int kShuffleEchoesMin = 6;

// Dropped ball: gaps never grow; the last is at most half a step but never under the per-step cap.
constexpr int kBallEchoesMin = 8;
constexpr int kBallEndBars = 2;
constexpr int kBallLastGapMax = 12;

// Seismic: gaps never shrink, the last at least 4x the first; echoes in bar 1 >= 2x bar 2's >= bar 3's.
constexpr int kSeismicGrowth = 4;
constexpr int kSeismicEchoesMin = 8;

// Hits a bar, whole world, bars 2 to 16 (after the first roll has built up).
constexpr int kGrooveHitsMin = 3, kGrooveHitsMax = 24;

// At any Mischief no echo is louder than its shock, and a roll has at most this many times its hits at Mischief 0.
constexpr int kMischiefHitsFactor = 2;
// At Mischief 0 every roll is silent within this many bars, at both extremes of DRIFT: an opening corridor must decay,
// not drone.
constexpr int kRollEndBars = 4;
// A shock on every 16th: no drops, hits a bar inside these, channels at kMinSameChannelGap or more.
constexpr int kDenseHitsMin = 3, kDenseHitsMax = 64;

// Tension rises within one tick of a shock and is 0 once every roll has ended.

}   // namespace bounds
