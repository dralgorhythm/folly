// What the governor and the MIXER's meter count in: one plain voice = 1.0 u. It was the plain voice of the retired CATHODE (one oscillator, a
// state-variable low-pass, nothing else); an engine says its own cost in the same unit (EngineDesc::cost, held to the emulator's counts by
// tests/qemu/costs.cpp). The governor reads real cycles, so a wrong figure only mis-orders the degrade ladder.
#pragma once

namespace cost {

constexpr int kPlainCycles = 249;   // cycles a sample of the plain voice on the board
constexpr int kVoiceBudget = 32;    // plain voices that bring the board from idle (3.9%) to the governor's 85%, sounding together (x 1.20), at the 520 MHz it ships with (550: 33)

// Measured on the board in the full mix (cards K6 and K7).
constexpr float kSamplerVoice = 1.04f;   // one voice of a sampler lane, its lane with it

// A lane's movers (app/Mover.h), from the emulator's counts (docs/LEDGER.md, mover.lanes and mover.colour): each one at work, and what a moved FILTER,
// and a moved LEVEL or PAN, make COLOUR do.
constexpr float kMover = 0.06f;
constexpr float kMoverVoice = 0.13f;   // each voice whose PITCH or engine a mover moves: its oscillators are set up again every block (PRISM's own LFO: engines/Prism.cpp cost)
constexpr float kMoverFilter = 0.34f;
constexpr float kMoverGain = 0.06f;
constexpr float kStrip = 0.26f;        // a lane's LOW, MID, HIGH and COMP, one or all (fx/lane/LaneStrip.h; row fx.strip)

// the effects
constexpr float kCostDelay = 1.6f;
constexpr float kCostReverb = 3.5f;    // PLATE
constexpr float kCostChorus = 1.5f;
constexpr float kCostComp = 0.35f;     // an estimate: 0.86 measured before it got its own kernel, by the emulator's counts since (4,870 to 1,894)
// off, clean, crunch, lead, bass, in a lane's slot at full WET, and the LITE voicing of any. Estimates: the emulator's counts (10,946 on CLEAN) by what the
// board needed for them before the amp ran a block a stage (K6: crunch 4.43 for 24,987).
constexpr float kCostAmp[5] = {0.0f, 1.9f, 2.1f, 2.3f, 2.4f};
constexpr float kCostAmpLite = 1.1f;

}  // namespace cost
