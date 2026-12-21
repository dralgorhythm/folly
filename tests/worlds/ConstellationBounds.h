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

}   // namespace bounds
