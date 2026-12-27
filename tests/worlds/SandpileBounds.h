// Sandpile groove bounds. Tune a preset to them; never widen a number here to fit one.
// Every run: the default preset (8 x 8, HOLD every 4 bars), 3 seeds x 64 bars (16 phrases), Mischief 0 unless stated.
// Ticks: 24 a step, 96 a beat, 384 a bar. Rescaled readings are 0..65535.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 64, kHoldBars = 4, kPhrases = kBars / kHoldBars;
constexpr int kGoldenBars = 16;

// No avalanche hit on or after the downbeat, all inside the last beat. Not clipped: its last wave is at
// most this percent of its loudest, in velocity.
constexpr int kReleaseWindowTicks = 96;
constexpr int kLastOverLoudestPct = 50;

// Grain hits a bar between releases, at default POUR.
constexpr int kTrickleMin = 2, kTrickleMax = 8;

// Of release size, in cells toppled. At least 1 in 4 is twice the median, at most 1 in 8 empty.
constexpr int kSizeCvPctMin = 30;
constexpr int kBigShareDiv = 4, kBigFactor = 2;
constexpr int kEmptyShareDiv = 8;

// Percent of full scale: the rise across a held phrase, the drop on a release at least twice the median.
constexpr int kTensionRisePct = 30, kTensionDropPct = 40;

// Mischief moves the drop site and how hard a thrown grain lands, never when.
constexpr int kMinSameChannelGap = 6;
constexpr int kGrainVelMax = 96;   // thrown from the top of a dam by MISCHIEF: still under a hard hit

}   // namespace bounds
