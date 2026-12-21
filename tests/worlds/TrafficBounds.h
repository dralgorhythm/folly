// Traffic groove bounds (W08). No demo-deputy table existed for Traffic, so these are the stream's own, taken from audit 03
// §3.3 (the model, its sim, its musical verdict) and the face's feedback map (research/aesthetics/feedback-map.md), and
// written before the presets were tuned. A preset that sounds right but breaks one goes back to the demo deputy, never a
// wider number here.
//
// Every run: 3 seeds x 32 bars unless stated. Ticks: 24 a step, 96 a beat, 384 a bar. Readings are 0..65535.
#pragma once

namespace bounds {

constexpr int kSeeds = 3, kBars = 32, kGoldenBars = 16;

// "With no noise it is a fixed loop" (audit 03): at Mischief 0 every preset's road state repeats within kLoopBars, and the
// free-flowing presets (Lane, Ring Road) loop in at most kFreeLoopBars from the first bar, as ROAD / gcd(ROAD, LIMIT) steps.
constexpr int kLoopBars = 64, kFreeLoopBars = 4;

// Hits per flag per bar, the mean over the run, at Mischief 0 (Mischief brakes cars, so it only thins them):
// Lane is a sparse percussion part, Ring Road and Market Day a busy one, Rush Hour hats ("too dense for anything but hats
// unless vmax is low": audit 03, so the dense preset is the hat one, and it stays under every 16th).
constexpr int kLaneMin = 2, kLaneMax = 6;
constexpr int kBusyMin = 4, kBusyMax = 12;
constexpr int kRushMin = 8, kRushMax = 15;

// Glitch pole: at LIMIT >= 2 a pass falls where the car crosses, so at least kOffGridPct of Rush Hour's hits are off the
// 16th; at LIMIT 1 a car crosses one cell a step and every hit is on it.
constexpr int kOffGridPct = 30;

// "With noise it reads as probability", and the jam is legible: at Mischief kJamMischief, Rush Hour stops cars (TENSION
// peaks at >= kJamTensionPct of full scale in every 8 bars), and the jam's tail (PHASE) moves backwards against the cars
// at least kBackShareDiv times as often as forwards.
constexpr int kJamMischief = 48, kJamTensionPct = 25, kJamWindowBars = 8, kBackShareDiv = 3;

// Rush Hour at Mischief 0 never brakes at random: no Mischief tick, and no car stops.

// Contract rules: no channel under the 6-tick gap and none dropped by the host; velocity 1..127; rank < kRanks; state <=
// cap::kWorldBytes; Energy subset (a pass's rank is its car's, every rank sounds); CYCLE with Mischief 0 loops exactly;
// Mischief 64 with CYCLE 2 makes the loops differ.
constexpr int kMinSameChannelGap = 6;

// Longest silence of the whole world in Ring Road (no noise): one beat.
constexpr int kRingSilenceTicks = 96;

// Demo deputy's additions (research/kernel-bounds.md, reviewed 2026-12-21):
// every world: Energy subset exact (ticks and channels), and each named reading moves >= kReadingMovePct of full scale over
// 8 bars in at least one preset; Traffic: (1) free flow at Mischief 0 has TENSION exactly 0; (2) Rush Hour's SPREAD at
// kJamMischief moves >= kReadingMovePct within every 8 bars; (3) velocity carries speed: mean velocity at LIMIT 5 is at least
// kLimitVelGap above LIMIT 1, other knobs fixed.
constexpr int kReadingMovePct = 15, kReadingWindowBars = 8, kLimitVelGap = 12;

}   // namespace bounds
