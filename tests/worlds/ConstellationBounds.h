// Each preset x 3 seeds x 16 bars, MISCHIEF 0 unless stated. A preset that breaks a bound is a design question, never a
// wider number here.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;

// A star's hits land on 16ths.
constexpr int kGridTicks = 24;

// All channels together: the mean over the bars, and no bar under the floor.
constexpr int kHitsPerBarMeanMin = 8, kHitsPerBarMeanMax = 24;
constexpr int kHitsPerBarMin = 4;

// Ticks, of the whole world: two beats.
constexpr int kLongestSilenceMax = 192;

// Presets whose cycle is not a whole number of bars.
constexpr int kOddCyclesMin = 2;

// The share of (step, channel) hits that change when TILT moves the strip by a third of its travel.
constexpr int kTiltChangesPctMin = 50;

// How well TENSION, read at a sector's start, follows the hits of the next sector.
constexpr int kTensionCorrPctMin = 50;

// Percent of full scale a reading moves in at least one preset, over one cycle or 8 bars (the shorter).
constexpr int kReadingMovePctMin = 15;
constexpr int kReadingBarsMax = 8;
// A shooting star crosses the eight channels in order, one hit each, quieter than any star.
constexpr int kRankZeroGapBarsMax = 2;
constexpr int kMeteorsPerBarMax = 1, kMeteorRank = 1;

}   // namespace bounds
