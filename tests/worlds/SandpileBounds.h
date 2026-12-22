// Sandpile groove bounds, set by the demo deputy (docs/KERNEL_BOUNDS.md, "Sandpile (W04)") from audit 03
// §3.8 and the demo set, committed before the kernel. A golden may only be pinned inside them; a preset that
// sounds right but breaks one goes back to the demo deputy, never a wider number here.
//
// Every run: the default preset (8 x 8, HOLD every 4 bars), 3 seeds x 64 bars (16 phrases), Mischief 0 unless
// stated. Ticks: 24 a step, 96 a beat, 384 a bar. Rescaled readings are 0..65535.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 64, kHoldBars = 4, kPhrases = kBars / kHoldBars;
constexpr int kGoldenBars = 16;

// Fills end on the one: every avalanche hit falls inside the last beat of its phrase, none on or after the
// downbeat. Not clipped: the last sounded wave of an avalanche is at most half the velocity of its loudest.
constexpr int kReleaseWindowTicks = 96;
constexpr int kLastOverLoudestPct = 50;

// Nothing between releases except the trickle: at default POUR, 2 to 8 grain hits a bar.
constexpr int kTrickleMin = 2, kTrickleMax = 8;

// "Will it fill, and how big?" across the 16 phrases: coefficient of variation of release size (cells toppled)
// >= 0.3; at least 1 in 4 releases at least twice the median; at most 1 in 8 empty.
constexpr int kSizeCvPctMin = 30;
constexpr int kBigShareDiv = 4, kBigFactor = 2;
constexpr int kEmptyShareDiv = 8;

// Tension loads and lets go: never falls inside a held phrase, rises by >= 30% of full scale across it, and drops
// by >= 40% of full scale on a release at least twice the median.
constexpr int kTensionRisePct = 30, kTensionDropPct = 40;

// Contract rules: no channel under the 6-tick gap; velocity <= 127; state <= cap::kWorldBytes; Energy subset
// (rank = wave number, the trickle at rank 0); CYCLE with Mischief 0 loops exactly; Mischief moves the drop site
// and how hard a thrown grain lands, never when.
constexpr int kMinSameChannelGap = 6;
constexpr int kGrainVelMax = 96;   // thrown from the top of a dam by MISCHIEF: still under a hard hit

}   // namespace bounds
