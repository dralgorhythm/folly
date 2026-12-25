// SWITCHYARD's bounds, from the trial it was picked from (its tests/keep.js, and the lab that listened to 23 breaks), written down before the kernel
// was checked against them. A kernel that misses one is wrong, not the number.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16, kRounds = kBars / 2;

// Each preset over 16 bars: the share of its beats that play somewhere else than written, in percent, and how many different orders of the two bars it plays
struct Groove { int movedMin, movedMax, ordersMin; };
constexpr Groove kGroove[] = {{25, 60, 4}, {20, 60, 4}, {10, 45, 3}, {50, 90, 7}};   // LAST TRAM, SHIFT CHANGE, TAIL FIRST, NIGHT LINE

constexpr int kHeardPct = 85;         // a tram out of its door stands on another beat of the bar: 2 for 6 is nearly silent in a break that repeats its bar
constexpr int kNoRepeat = 4;          // rounds before an order may come again, home aside
constexpr int kAnswerBeats = 2;       // a turned knob is heard by then, at any moment of the bar
constexpr int kHomeBeats = 9;         // HOME at ALWAYS: everyone is back by then
constexpr int kAwayPct = 15;          // AWAY moves this much of its range within 8 bars, in some preset
constexpr int kMischiefPct = 60;      // MISCHIEF half way up: of the rounds that shuffle, those with a swap across the backbeat
constexpr int kSettledTicks = 24;     // what a step plays is settled a step before the one before it ends (World.h, RIDE b)

}   // namespace bounds
