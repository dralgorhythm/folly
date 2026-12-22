// What the governor and the MIXER's meter count in: one plain voice = 1.0 u. It was the plain voice of the retired CATHODE (one oscillator, a
// state-variable low-pass, nothing else), and the numbers below are from a run of it on the board; an engine says its own cost in the same unit
// (EngineDesc::cost, checked on the board). The governor reads real cycles, so a wrong figure only mis-orders the degrade ladder.
#pragma once

namespace cost {

constexpr int kPlainCycles = 249;   // cycles a sample of the plain voice on the board
constexpr int kVoiceBudget = 33;    // plain voices that bring the board from idle (3.9%) to the governor's 85%, sounding together (x 1.20)

constexpr float kSamplerVoice = 0.713f;   // one voice of a sampler lane

// the effects
constexpr float kCostDelay = 2.478f;
constexpr float kCostReverb = 4.633f;
constexpr float kCostChorus = 1.518f;
constexpr float kCostComp = 1.834f;   // not in the bench's presets: the host's ratio to the reverb
constexpr float kCostAmp[5] = {0.0f, 2.903f, 3.549f, 3.790f, 3.790f};   // off, clean, crunch, lead, bass

}  // namespace cost
