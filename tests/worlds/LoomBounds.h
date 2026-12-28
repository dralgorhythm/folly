// Loom's groove bounds: a preset that breaks one is changed, never the number.
// Every run: each preset, 3 seeds x 16 bars, Mischief 0 unless stated. Ticks: 24 a step, 96 a beat, 384 a bar.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;

// Every hit falls at most a 32nd after its 16th line, never early, so QUANTIZE 100 lands it on a 16th
constexpr int kLateMaxTicks = 12;

// Hits a bar. No channel is silent for more than a beat plus the shuttle's flight.
constexpr int kChannelHitsMin = 4, kChannelHitsMax = 12;
constexpr int kChannelSilenceMax = 96 + kLateMaxTicks;

// At Mischief 0 the hits repeat every period picks, rounded up to even, as the shuttle turns each pick. Herringbone,
// Tabby, Satin, Homespun
constexpr int kPeriod[] = {6, 2, 5, 3};

// At the lowest Energy (rank 0, the crossings)
constexpr int kRank0PerChannelPerBarMin = 1;

// The hits at FLOAT d are a subset of those at d + 1. SHIFT 0: all eight channels sound on the same picks.

// At Mischief 127 at most 1 in 8 warp-picks changes, an added hit is quiet and heard at GROUND, and no crossing on a
// beat goes missing
constexpr int kErrorShareDivMin = 8;
constexpr int kGhostVelMax = 64, kGhostRank = 1;

// Each reading moves at least this much of full scale over one cycle or 8 bars in at least one preset
constexpr int kReadingMovePct = 15;
// Herringbone's TENSION span over one period. Rank-0 crossings' mean velocity over ranks 2 and up.
constexpr int kHerringboneTensionSpanPct = 25;
constexpr int kAccentGap = 16;

// Contract rules, for every World
constexpr int kMinSameChannelGap = 6;

}   // namespace bounds
