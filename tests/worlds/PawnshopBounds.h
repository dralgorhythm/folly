// PAWNSHOP: what its interest must do for the ear. A kernel that misses a bound is wrong, not the number.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 24;
constexpr int kMinSameChannelGap = 24;   // ticks: a shelf has one voice, on the 16ths

// Left alone after four bars of playing, each preset with interest, on ALL SHELVES: the last bar before the calling in
// has at least so many % of the first quiet bar's hits. Only that one may fill every 16th.
constexpr int kClimbMin = 180;
constexpr int kFullMost = 15;
// The same over all the plain lanes together; a kick on every beat owes only beats, and stays as it is
constexpr int kPlainClimb = 150;
// ... and no bar on the way has fewer hits than the one before, by more than
constexpr int kDip = 1;
// quiet bars before all is called in may differ from TERM by
constexpr int kTermOff = 0;

// While you play every bar, hits a bar on ALL SHELVES
constexpr int kUnderYouMost = 8;

// The least % of the hits that a stop of BUYS, RATE, TERM, SHELVES changes, over 32 bars, eight of them played
constexpr int kHeard[] = {12, 9, 12, 9};

}   // namespace bounds
