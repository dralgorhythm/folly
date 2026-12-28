// The unit of the governor and MIXER's meter: one plain voice (one oscillator, a state-variable low-pass) = 1.0 u. An
// engine gives its own cost (EngineDesc::cost, checked by tests/qemu/costs.cpp). The governor reads real cycles, so a
// wrong figure only mis-orders the ladder.
#pragma once

namespace cost {

constexpr int kPlainCycles = 249;   // cycles a sample on the board
// plain voices from idle (3.9%) to the governor's 85%, sounding together (x 1.20), at 520 MHz
constexpr int kVoiceBudget = 32;

constexpr float kSamplerVoice = 1.04f;   // measured on the board, its lane included

// A lane's movers (docs/LEDGER.md, mover.lanes and mover.colour): each one at work, and what a moved FILTER, LEVEL or
// PAN makes COLOUR do.
constexpr float kMover = 0.06f;
// each voice whose PITCH or engine is moved: its oscillators are set up again every block (more for PRISM's ADDITIVE)
constexpr float kMoverVoice = 0.13f;
constexpr float kMoverFilter = 0.34f;
constexpr float kMoverGain = 0.06f;
constexpr float kStrip = 0.26f;   // a lane's LOW, MID, HIGH and COMP, one or all (fx/lane/LaneStrip.h)
constexpr float kStripCut = 0.18f, kStripWidth = 0.08f;

constexpr float kCostDelay = 1.6f;
constexpr float kCostReverb = 3.5f;   // PLATE
constexpr float kCostChorus = 1.5f;
constexpr float kCostComp = 0.35f;   // an estimate
// off, clean, crunch, lead, bass, and the LITE voicing of any: estimates, held by tests/qemu/lane_costs.cpp
constexpr float kCostAmp[5] = {0.0f, 1.6f, 1.8f, 2.0f, 2.1f};
constexpr float kCostAmpLite = 1.15f;

}   // namespace cost
