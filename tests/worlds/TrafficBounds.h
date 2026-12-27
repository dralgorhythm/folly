// Traffic groove bounds. Tune a preset to them; never widen a number here to fit one.
// Every run: 3 seeds x 32 bars unless stated. Ticks: 24 a step, 96 a beat, 384 a bar. Readings are 0..65535.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 32, kGoldenBars = 16;

// How soon a road state repeats with no noise; the free-flowing presets (Lane, Ring Road) loop as ROAD / gcd(ROAD,
// LIMIT) steps.
constexpr int kLoopBars = 64, kFreeLoopBars = 4;

// Hits per flag per bar, the mean over the run at Mischief 0: Mischief brakes cars, so it only thins them. Rush Hour is
// hats.
constexpr int kLaneMin = 2, kLaneMax = 6;
constexpr int kBusyMin = 4, kBusyMax = 12;
constexpr int kRushMin = 8, kRushMax = 15;

// Percent of Rush Hour's hits off the 16th at LIMIT >= 2; at LIMIT 1 every hit is on it.
constexpr int kOffGridPct = 30;

// At kJamMischief TENSION peaks this high (of full scale) in every window, and the jam's tail (PHASE) moves backwards
// at least kBackShareDiv times as often as forwards.
constexpr int kJamMischief = 48, kJamTensionPct = 25, kJamWindowBars = 8, kBackShareDiv = 3;

// Rush Hour at Mischief 0 never brakes at random: no Mischief tick, and no car stops.

constexpr int kMinSameChannelGap = 6;

// Of the whole world in Ring Road, with no noise: one beat.
constexpr int kRingSilenceTicks = 96;

// Percent of full scale each named reading moves over the window in at least one preset (Rush Hour's SPREAD in every
// window). Velocity carries speed: its mean at LIMIT 5 is this much above LIMIT 1.
constexpr int kReadingMovePct = 15, kReadingWindowBars = 8, kLimitVelGap = 12;

}   // namespace bounds
