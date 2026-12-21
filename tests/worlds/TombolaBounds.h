// Tombola groove bounds (research/kernel-bounds.md, "Tombola (W07)"), written by the W07 stream from audit 03 §3.1 and
// design L19 before the kernel, since no demo set uses Tombola (T2 picked Fireflies and Sandpile); the demo deputy owns
// them from here. A golden may only be pinned inside them; a preset that sounds right but breaks one goes back to the
// demo deputy, never a wider number here.
//
// The audit's verdict is the thing to beat: "either a non-repeating scatter or a dense machine-gun tied to the spin". So
// the bounds ask that the settling presets hold a steady texture bar after bar (a found loop, near enough that CYCLE
// makes it exact), that the scatter preset really scatters, that no preset machine-guns, and that BOUNCE is the knob
// between the two.
//
// Every run: 3 seeds x 16 bars, Mischief 0, CYCLE off, nothing heard, unless stated. Ticks: 24 a step, 96 a beat, 384 a bar.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;
constexpr int kSettleBars = 2;   // bars 0..1 are the beads' first fall from where reset put them; texture bounds start after

// Hits a bar, bars kSettleBars..15, per preset (Tumble, Cartwheel, Drift, Rattle): never silent, never a machine-gun
// (at most 2 a step on average).
constexpr int kHitsMin[4] = {3, 6, 6, 6};
constexpr int kHitsMax[4] = {10, 16, 20, 32};

// A steady texture (the settling presets, Tumble, Cartwheel and Drift): the busiest bar has at most this many more hits
// than the quietest, and the loudest hit of every bar is at least kLoudestMin (the tumble lands).
constexpr int kSteadySpread = 3;
constexpr int kLoudestMin = 80;

// The scatter (Rattle): at most 1 in 4 consecutive bar pairs share their 16th pattern (a 16th is "hit" if any bead
// sounds in it).
constexpr int kScatterSameMaxPct = 25;

// BOUNCE is the knob between the two, on Tumble's other knobs: at BOUNCE 127 more hits a bar than at BOUNCE 0, and fewer
// consecutive bars sharing a 16th pattern.
constexpr int kBounceLow = 0, kBounceHigh = 127;

// SPIN still: once the beads settle they are silent (no hit after bar kStillQuietBar); a heard hit shakes the table and
// sounds within a beat.
constexpr int kStillQuietBar = 3;
constexpr int kShakeWithinTicks = 96;

// Energy: at least two ranks in every preset (so Energy thins it), and hits at level e are a subset of hits at e + 1.
constexpr int kRanksMin = 2;

// Every world (kernel-bounds.md): each reading moves at least this % of full scale over kReadingBars in at least one preset.
constexpr int kReadingMovePct = 15, kReadingBars = 8;

// Contract rules: no channel under the 6-tick gap (the host drops nothing); velocity <= 127; state <= cap::kWorldBytes;
// CYCLE with Mischief 0 loops exactly (1, 2 and 4 bars); Mischief changes a CYCLE's passes; the seed only moves where
// the beads start (two seeds give the same density from bar 4 on, within kSeedHitsTolPct of the larger count).
constexpr int kMinSameChannelGap = 6;

// The WORLD page's scene (design L19: a fixed polygon, a moving gravity arrow, a few beads): board tiles (32 x 20) that move
// from one frame to the next while Cartwheel plays at 120 BPM and 30 fps, worst frame (measured 34 at the kernel; Fireflies' LEDGER row is 79).
constexpr int kSceneTilesMax = 48;
constexpr int kSeedHitsTolPct = 20;

}   // namespace bounds
