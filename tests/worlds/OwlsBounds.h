// OWLS bounds, from the design thread's rules and measured table for issue 1485 (impact.py), written down before the kernel was checked against them.
// The issue's bar: every stop of every knob is heard, and seen on a stopped page. A kernel or a page that misses one is wrong, not the number.
//
// Lanes: six kinds of lane it may hear, 16 bars each. A stop's change is the share of the owls' hits that differ from the stop before: another
// moment, another owl, or an eighth louder or softer. Ticks: 24 a step, 96 a beat, 384 a bar.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;
constexpr int kMinSameChannelGap = 6;   // the host never drops a hit
constexpr int kLoudApart = 12;          // percent

// The least change in percent of each knob's stops, with the two owls awake of a new slot: on five kinds of lane, and on hats that fill every 16th.
struct Heard { int lanes, hats; };
constexpr Heard kHeard[] = {{67, 60}, {82, 28}, {91, 100}, {20, 17}};   // TURN, WAIT, MANNERS, AWAKE

// ... and what each stop moves of a stopped page, in art pixels of 57,600, the knob cells' own words left out: with all four awake, and with a new slot's two
struct Seen { int four, two; };
constexpr Seen kSeen[] = {{4000, 4000}, {1500, 1500}, {2000, 1000}, {500, 500}};

// A preset over a lane that keeps playing: hits a bar, all four owls, bars 2 to 16. Never a drone, never nothing for longer than the longest turns.
constexpr int kGrooveHitsMax = 48;       // hats on every 16th, ROWDY, all of it said twice, and MISCHIEF full
constexpr int kSilentBarsMax = 4;       // two bars of yours and two of theirs

// Not Aftershock: with your turn, theirs and two quiet ones between, no owl sings over you.

}   // namespace bounds
