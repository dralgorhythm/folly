// Constellation groove bounds (W05 #150), committed before the kernel. No demo deputy wrote these: they come from audit 03 §3.2
// ("an exact loop, odd metres, the cleanest Energy") and a Python run of the design over the Bright Sky stars (the PR states it).
// A golden may only be pinned inside them; a preset that breaks one is a design question, never a wider number here.
//
// Every run: each preset x 3 seeds x 16 bars, Mischief 0 unless stated.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;

// An exact loop: the hit list repeats every sky (sectors x steps a sector, in steps) and is the same for every seed.
// On the grid: every star hit lands on a 16th (a sector's stars are placed on the steps it spans).
constexpr int kGridTicks = 24;

// Density, all channels together: the mean over 16 bars, and no bar under the floor (the sky never goes dark).
constexpr int kHitsPerBarMeanMin = 8, kHitsPerBarMeanMax = 24;
constexpr int kHitsPerBarMin = 4;

// No gap of the whole world longer than two beats.
constexpr int kLongestSilenceMax = 192;

// Odd metres: the default sky's cycle is not a whole number of bars for at least two of the presets (the audible content, audit 03).
constexpr int kOddCyclesMin = 2;

// Energy: rank is a function of brightness alone, brighter never ranked after fainter, and rank 0 (what survives the
// lowest Energy) sounds in every cycle of every preset.
// TILT is a second seed: moving the strip by a third of its travel changes at least this share of the (step, channel) hits.
constexpr int kTiltChangesPctMin = 50;

// Mischief: a shooting star. Mischief 127 fires one at least once in 16 bars; the stars' own hits are untouched (a subset).
// TENSION (the stars ahead): read at a sector's start, it correlates with the hits of the next sector at least this well (%).
constexpr int kTensionCorrPctMin = 50;

// Added by the demo deputy's review (docs/KERNEL_BOUNDS.md, 2026-12-21):
// every world: Energy subset (hits at rank <= r are a subset of those at rank <= r + 1, exact), and each named reading moves at
// least this share of full scale over one cycle or 8 bars (the shorter) in at least one preset.
constexpr int kReadingMovePctMin = 15;
constexpr int kReadingBarsMax = 8;
// Constellation: (1) at the lowest Energy (rank 0 only) every preset sounds at least once every 2 bars; (2) velocity is monotone in
// brightness; (3) at most one shooting star a bar; it crosses the eight channels in order, one hit each, at least kMinHitGap apart, never two on
// one tick, every hit rank 1 and quieter than any star (so never the loudest of its bar). 2026-12-22: it was one hit on one channel at rank 3.
constexpr int kRankZeroGapBarsMax = 2;
constexpr int kMeteorsPerBarMax = 1, kMeteorRank = 1;

}   // namespace bounds
