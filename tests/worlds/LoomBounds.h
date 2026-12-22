// Loom groove bounds (W06 #147), committed before the kernel, from audit 03 §3.7, docs/KERNEL_BOUNDS.md's
// proxies and design section 16 (Loom is Dust: odd loops that drift against the bar). No demo deputy wrote them
// ahead of the stream, so the stream did; a preset that sounds right but breaks one goes back to the design
// owner, never a wider number here.
//
// Every run: each preset, 3 seeds x 16 bars, Mischief 0 unless stated. Ticks: 24 a step, 96 a beat, 384 a bar.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 16;

// The grid. One pick a 16th: every hit falls at most a 32nd (the shuttle's flight, 12 ticks) after its 16th line,
// so QUANTIZE 100 lands every hit on a 16th and nothing ever comes early.
constexpr int kLateMaxTicks = 12;

// Density: each channel 4 to 12 hits a bar in every preset (a herringbone's turn lifts one band two picks in three;
// a hat lane, never a 16th roll), and the cloth as a whole
// never silent for more than a beat (no channel silent for more than a beat plus the shuttle's flight).
constexpr int kChannelHitsMin = 4, kChannelHitsMax = 12;
constexpr int kChannelSilenceMax = 96 + kLateMaxTicks;

// Repetition: at Mischief 0 the cloth repeats every period picks and the hit list exactly every period picks
// rounded up to an even count (the shuttle turns each pick, so an odd draft strums each repeat the other way); the
// presets' periods are the ones the drafts promise: Herringbone 6 (drifts over the bar: bar 1 and bar 2 differ), Tabby 2, Satin 5, Homespun 3.
constexpr int kPeriod[] = {6, 2, 5, 3};

// Energy: at the lowest Energy (rank 0, the crossings) every channel still sounds in every bar.
constexpr int kRank0PerChannelPerBarMin = 1;

// FLOAT nests: with the other knobs fixed, the hits at FLOAT d are a subset of the hits at d + 1 (ticks and
// channels), so FLOAT is a density knob that never moves a hit.
// SHIFT 0 threads every warp on one shaft: all eight channels sound on the same picks.

// Mischief (thread errors): never at 0; at 127, at most 1 in 8 warp-picks changed, an added hit is quiet and at
// rank 1 (so it is heard at GROUND; the thinnest rank, until W79, was heard only at PEAK), no crossing on a beat goes missing,
// and Mischief 64 with CYCLE 2 makes the cycles differ.
constexpr int kErrorShareDivMin = 8;
constexpr int kGhostVelMax = 64, kGhostRank = 1;

// Demo deputy additions (docs/KERNEL_BOUNDS.md, reviewed 2026-12-21).
// Every world: each reading moves >= 15% of full scale over one cycle or 8 bars in at least one preset.
constexpr int kReadingMovePct = 15;
// Loom (1): in Herringbone TENSION spans >= 25% of full scale over one period; PHASE rises through each repeat and
// falls once at its end. (2) Accent: the rank-0 crossings' mean velocity >= 16 above the mean of ranks 2 and up.
// (3) The strum: one pick's hits span <= kFlight ticks, in channel order, and the order turns every pick.
constexpr int kHerringboneTensionSpanPct = 25;
constexpr int kAccentGap = 16;

// Contract rules: no channel under the 6-tick gap; velocity <= 127; state <= cap::kWorldBytes; CYCLE with
// Mischief 0 loops exactly; rank and value a pure function of the inputs.
constexpr int kMinSameChannelGap = 6;

}   // namespace bounds
