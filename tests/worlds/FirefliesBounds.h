// Fireflies groove bounds, set by the demo deputy (research/kernel-bounds.md, "Fireflies (S08)") from
// audit 03's simulations, committed before the kernel. A golden may only be pinned inside them; a
// preset that sounds right but breaks one goes back to the demo deputy, never a wider number here.
//
// Every run: 3 seeds x 16 bars, RATE one flash per beat, COUNT 8, Mischief 0. "Aligned" = within
// ±8 ticks of a beat (96 ticks). Knob units are the audit's simulation units at one flash a beat
// (phase per tick out of 65536, a beat is 683); the kernel's knob maps state how a knob reaches them.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16, kCount = 8, kAlignTol = 8;
constexpr int kMeasureFrom = 8;   // "bars 9 to 16", zero-based

// Scattered: detune 40, K 0
constexpr int kScatteredAlignedMax = 40;                 // [sim: 24%]
constexpr int kScatteredHitsMin = 3, kScatteredHitsMax = 5;   // per channel per bar
constexpr int kScatteredMinGap = 12;                     // ticks between two flashes of one channel
constexpr int kScatteredSpreadMin = 50;                  // % of full scale (8 evenly spaced = 87.5%, the most there is)

// Flams: detune 40, K 30
constexpr int kFlamsAlignedMin = 50, kFlamsAlignedMax = 90;   // [sim: 75%]
constexpr int kFlamsHitsMin = 3, kFlamsHitsMax = 5;           // 4 ± 1
constexpr int kFlamsBeatPctMin = 30;                          // beats with 2+ channels within 24 ticks

// Locked: detune 40, K 100
constexpr int kLockedAlignedMin = 95;                    // [sim: 100%]
constexpr int kLockedHitsPerChannel = 4;                 // exactly, after bar 8; consecutive bars identical
constexpr int kLockedSpreadMax = 10;                     // % of full scale
constexpr int kLockedTensionMax = 5;                     // % of full scale once locked
constexpr int kLockedDriftBars = 64;                     // aligned share must not fall over 64 bars

// Pendulum: K 0, DETUNE at the ladder: channel i makes exactly k + i flashes per cycle, all flash at tick 0 of each cycle.

// Convergence, from Scattered on a bar line. The slow pull of the demo's bars 17 to 24 comes from
// ramping COUPLING, not from a slow kernel (demo deputy, 2026-12-19):
//  - a jump to Locked's K locks (>= 95% aligned) within 2 bars;
//  - a linear ramp from 0 to Locked's K over 8 bars is >= 95% aligned by bar 8, and its 2-bar moving
//    average never falls more than 5 points on the way.
constexpr int kJumpLockBars = 2;
constexpr int kConvergeBars = 8, kConvergeAlignedMin = 95;
constexpr int kConvergeMaxDip = 5;                       // points, on the 2-bar moving average
constexpr int kConvergeTensionMin = 25;                  // % of full scale, in the bar after the jump

// Whole world, COUNT >= 4: no gap longer than one beat.
constexpr int kLongestSilenceMax = 96;

}   // namespace bounds
