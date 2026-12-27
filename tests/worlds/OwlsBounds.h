// OWLS: every stop of every knob is heard, and seen on a stopped page. A kernel or page that misses a bound is wrong, not the number.
// Six kinds of lane, 16 bars each. A stop's change is the share of the owls' hits that differ from the stop before: another moment, another owl, or
// an eighth louder or softer.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;
constexpr int kMinSameChannelGap = 6;   // ticks: the host never drops a hit
constexpr int kLoudApart = 12;          // percent

// The least % a stop changes, with a new slot's two owls awake: on five kinds of lane, and on hats that fill every 16th.
struct Heard { int lanes, hats; };
constexpr Heard kHeard[] = {{67, 60}, {82, 28}, {91, 100}, {20, 17}};   // TURN, WAIT, MANNERS, AWAKE

// The least a stop moves of a stopped page, in art pixels of 57,600 without the knob cells' words.
struct Seen { int four, two; };
constexpr Seen kSeen[] = {{4000, 4000}, {1500, 1500}, {2000, 1000}, {500, 500}};

// Hits a bar over a lane that keeps playing, all four owls, bars 2 to 16.
constexpr int kGrooveHitsMax = 48;       // hats on every 16th, ROWDY, all of it said twice, and MISCHIEF full
constexpr int kSilentBarsMax = 4;       // two bars of yours and two of theirs

// Not Aftershock: with your turn, theirs and two quiet ones between, no owl sings over you.

}   // namespace bounds
