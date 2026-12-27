// What the governor and the MIXER's meter count in: one plain voice (one oscillator, a state-variable low-pass) = 1.0 u. An engine gives its own cost in
// it (EngineDesc::cost, held to the emulator's counts by tests/qemu/costs.cpp). The governor reads real cycles: a wrong figure only mis-orders the ladder.
#pragma once

namespace cost {

constexpr int kPlainCycles = 249;   // cycles a sample on the board
constexpr int kVoiceBudget = 32;    // plain voices that bring the board from idle (3.9%) to the governor's 85%, sounding together (x 1.20), at 520 MHz

// Measured on the board in the full mix.
constexpr float kSamplerVoice = 1.04f;   // one voice of a sampler lane, its lane with it

// A lane's movers, from the emulator's counts (docs/LEDGER.md, mover.lanes and mover.colour): each one at work, and what a moved FILTER, LEVEL or PAN
// makes COLOUR do.
constexpr float kMover = 0.06f;
constexpr float kMoverVoice = 0.13f;   // each voice whose PITCH or engine a mover moves: its oscillators are set up again every block (PRISM's ADDITIVE costs more)
constexpr float kMoverFilter = 0.34f;
constexpr float kMoverGain = 0.06f;
constexpr float kStrip = 0.26f;        // a lane's LOW, MID, HIGH and COMP, one or all (fx/lane/LaneStrip.h)
constexpr float kStripCut = 0.18f, kStripWidth = 0.08f;   // its LOW CUT and its WIDTH

constexpr float kCostDelay = 1.6f;
constexpr float kCostReverb = 3.5f;    // PLATE
constexpr float kCostChorus = 1.5f;
constexpr float kCostComp = 0.35f;     // an estimate
// off, clean, crunch, lead, bass, in a lane's slot, and the LITE voicing of any: estimates, held by tests/qemu/lane_costs.cpp
constexpr float kCostAmp[5] = {0.0f, 1.6f, 1.8f, 2.0f, 2.1f};
constexpr float kCostAmpLite = 1.15f;

}  // namespace cost
