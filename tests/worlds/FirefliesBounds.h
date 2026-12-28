// A preset that breaks a bound is changed, never the number. Every run: 3 seeds x 16 bars, RATE one flash per beat,
// COUNT 8, Mischief 0. "Aligned" = within ±8 ticks of a beat (96 ticks). Detune and K: phase per tick out of 65536 (a
// beat is 683).
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16, kCount = 8, kAlignTol = 8;
constexpr int kMeasureFrom = 8;   // bars 9 to 16, zero-based

// Scattered: detune 40, K 0
constexpr int kScatteredAlignedMax = 40;
constexpr int kScatteredHitsMin = 3, kScatteredHitsMax = 5;   // per channel per bar
constexpr int kScatteredMinGap = 12;   // ticks between two flashes of one channel
constexpr int kScatteredSpreadMin = 50;   // % of full scale (8 evenly spaced = 87.5%, the most there is)

// Flams: detune 40, K 30
constexpr int kFlamsAlignedMin = 50, kFlamsAlignedMax = 90;
constexpr int kFlamsHitsMin = 3, kFlamsHitsMax = 5;
constexpr int kFlamsBeatPctMin = 30;   // beats with 2+ channels within 24 ticks

// Locked: detune 40, K 100
constexpr int kLockedAlignedMin = 95;
constexpr int kLockedHitsPerChannel = 4;   // after bar 8; consecutive bars identical
constexpr int kLockedSpreadMax = 10;   // % of full scale
constexpr int kLockedTensionMax = 5;   // % of full scale once locked
constexpr int kLockedDriftBars = 64;

// Pendulum: K 0, DETUNE at the ladder: channel i makes exactly k + i flashes per cycle, all flash at tick 0 of each

// From Scattered on a bar line: a jump to Locked's K, and a linear ramp to it over 8 bars
constexpr int kJumpLockBars = 2;
constexpr int kConvergeBars = 8, kConvergeAlignedMin = 95;
constexpr int kConvergeMaxDip = 5;   // points, on the 2-bar moving average
constexpr int kConvergeTensionMin = 25;   // % of full scale, in the bar after the jump

constexpr int kLongestSilenceMax = 96;

}   // namespace bounds
