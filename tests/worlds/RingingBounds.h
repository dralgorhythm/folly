// Ringing bounds (W03), committed with the kernel. Ringing is not in the demo set, so the demo deputy set none in
// research/kernel-bounds.md; these are W03's, from audit 03 §3.5 and the ringers' published plain courses, and go to
// the demo deputy with the PR. A method that sounds right but breaks one goes back to the deputy, never a wider number.
// Ticks: 24 a step, 96 a beat, 384 a bar.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;

// The plain courses the methods must ring (rows from rounds back to rounds, never sooner), as change ringers know
// them (complib.org): {METHOD, BELLS, rows}. Grandsire and Stedman on an even BELLS ring a cover behind.
struct Course { int method, bells, rows; };
constexpr Course kCourses[] = {
    {0, 4, 8},   {0, 5, 10},  {0, 6, 12},  {0, 8, 16},                 // Plain Hunt: 2n rows
    {1, 4, 24},  {1, 5, 40},  {1, 6, 60},  {1, 8, 112},                // Plain Bob Minimus, Doubles, Minor, Major
    {2, 5, 30},  {2, 6, 30},  {2, 7, 70},  {2, 8, 70},                 // Grandsire Doubles, Triples (and with a cover)
    {3, 5, 60},  {3, 7, 84},  {3, 8, 84},                              // Stedman Doubles, Triples
};

// Every row: each bell strikes exactly once; a cover bell strikes last; at Mischief 0 with GAP 0 every strike is RATE
// after the one before, and a GAP adds its ticks only before a handstroke (every second row).
// On the bar: 4 or 8 bells (or 6 and 8 with a cover) at 16ths with GAP 0 start every row on a beat.
constexpr int kMinSameChannelGap = 6;

// The build and release: TENSION is 0 at rounds and peaks at least this much (of 65535) somewhere in every plain course.
constexpr int kTensionPeakPct = 60;

// Demo deputy's additions (research/kernel-bounds.md, 2026-12-21): (1) place taps: a lane on a place sounds once a row at a
// fixed offset, value = the bell, every working bell in every working place over a plain course; (2) the row home to rounds
// reads TENSION 0 and PHASE 0 on the tick it starts; (3) kGrooveHitsMax applies only faster than a 16th: at a 16th, 16 a bar.
// Every world: each named reading moves at least this much of full scale over 8 bars in at least one preset.
constexpr int kHitsAt16thMax = 16;
constexpr int kReadingMovePct = 15;

// Groove runs, every preset x 3 seeds x 16 bars: hits a bar, and the longest silence at most a strike plus a gap plus
// a clip (the pulse never stops).
constexpr int kGrooveHitsMin = 4, kGrooveHitsMax = 24;
constexpr int kClipTicks = 3;

// Energy: at the lowest level (rank 0) a 16ths preset still sounds every beat.
constexpr int kRank0PerBarMin = 4;

// Mischief: calls and clips move bells and time, never the pulse: hits a bar within this of the Mischief 0 run.
constexpr int kMischiefHitsDelta = 1;

}   // namespace bounds
