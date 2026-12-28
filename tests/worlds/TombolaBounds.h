// Tombola's groove. A preset or golden that breaks a bound is wrong, not the bound.
// Every run: 3 seeds x 16 bars, Mischief 0, CYCLE off, nothing heard, unless stated. Ticks: 24 a step, 96 a beat, 384 a
// bar.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;
constexpr int kSettleBars = 2;   // bars 0..1 are the beads' first fall

// Hits a bar: Tumble, Cartwheel, Drift, Rattle.
constexpr int kHitsMin[4] = {3, 6, 6, 6};
constexpr int kHitsMax[4] = {10, 16, 20, 32};

// Not Rattle: the busiest bar's hits over the quietest's, and the least velocity of every bar's loudest hit.
constexpr int kSteadySpread = 3;
constexpr int kLoudestMin = 80;

// Rattle: % of consecutive bar pairs that share their 16th pattern (a 16th is "hit" if any bead sounds in it).
constexpr int kScatterSameMaxPct = 25;

// On Tumble's other knobs: more hits at the high end, fewer consecutive bars sharing a 16th pattern.
constexpr int kBounceLow = 0, kBounceHigh = 127;

// SPIN still: no hit after bar kStillQuietBar; a heard hit shakes the table and sounds within a beat.
constexpr int kStillQuietBar = 3;
constexpr int kShakeWithinTicks = 96;

// In every preset, so that Energy thins it.
constexpr int kRanksMin = 2;

// Each reading moves at least this % of full scale over kReadingBars in at least one preset.
constexpr int kReadingMovePct = 15, kReadingBars = 8;

// Ticks: at this gap the host drops nothing.
constexpr int kMinSameChannelGap = 6;

// Board tiles (32 x 20) of the WORLD page's scene that move between frames, worst frame, Cartwheel at 120 BPM and 30
// fps (measured 34). Two seeds' density from bar 4 on agrees within kSeedHitsTolPct of the larger count.
constexpr int kSceneTilesMax = 48;
constexpr int kSeedHitsTolPct = 20;

}   // namespace bounds
