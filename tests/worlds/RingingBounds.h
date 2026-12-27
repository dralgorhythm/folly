// Ringing's bounds. A method that sounds right but breaks one is changed, never the number. Ticks: 24 a step, 96 a beat, 384 a bar.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;

// The plain courses, from rounds back to rounds, never sooner, as change ringers know them (complib.org). Grandsire and Stedman on an even BELLS
// ring a cover behind.
struct Course { int method, bells, rows; };
constexpr Course kCourses[] = {
    {0, 4, 8},   {0, 5, 10},  {0, 6, 12},  {0, 8, 16},                 // Plain Hunt: 2n rows
    {1, 4, 24},  {1, 5, 40},  {1, 6, 60},  {1, 8, 112},                // Plain Bob
    {2, 5, 30},  {2, 6, 30},  {2, 7, 70},  {2, 8, 70},                 // Grandsire
    {3, 5, 60},  {3, 7, 84},  {3, 8, 84},                              // Stedman
};

// A cover bell strikes last, and a GAP adds its ticks only before a handstroke (every second row). 4 or 8 bells (or 6 and 8 with a cover) at 16ths
// with GAP 0 start every row on a beat.
constexpr int kMinSameChannelGap = 6;

// of 65535, in every plain course; at rounds TENSION is 0
constexpr int kTensionPeakPct = 60;

// kGrooveHitsMax is for rates faster than a 16th. kReadingMovePct: of full scale, over 8 bars, in at least one preset.
constexpr int kHitsAt16thMax = 16;
constexpr int kReadingMovePct = 15;

// Hits a bar; the longest silence is a strike, a gap and a clip.
constexpr int kGrooveHitsMin = 4, kGrooveHitsMax = 24;
constexpr int kClipTicks = 3;

// at the lowest Energy a 16ths preset still sounds every beat
constexpr int kRank0PerBarMin = 4;

// hits a bar, against the Mischief 0 run
constexpr int kMischiefHitsDelta = 1;

}   // namespace bounds
