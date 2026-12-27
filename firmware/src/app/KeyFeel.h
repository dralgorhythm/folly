// The times and speeds behind the keys and knobs (app/UiKeys.cpp). Something used while a key is down made it a hold; nothing used, a tap.
#pragma once
#include <stdint.h>

namespace app::feel {

constexpr uint32_t kTapMs = 350;       // let go sooner, nothing else touched: a tap
constexpr uint32_t kGroundsMs = 250;   // L held this long: the lane keys are the Grounds
constexpr uint32_t kTogetherMs = 80;   // C, P or the small ring this long before a step's key: one press meant
constexpr uint32_t kSlipMs = 150;      // the dot this soon after + or -: a slip of the finger
constexpr uint32_t kSpentMs = 300;     // a borrowed page let go in mid-turn: that knob does nothing until it has rested this long
constexpr uint32_t kThoughtMs = 1000;  // a key that acts on release, held this long: thought better of it
constexpr uint32_t kHandOpensMs = 150;  // three bars this soon after C, P or a dot belongs to that hand

// A slow click is one step, a quick one a twentieth of the knob; a list of twenty or fewer goes one a click. The knob key held on a page with no level above makes
// every click a quick one.
constexpr float kTurnSteps = 20.0f;
constexpr float kMostStep = 12.0f;     // in a list of hundreds: more can't be read
constexpr float kSlow = 12.0f, kFast = 28.0f;   // clicks a second: up to here one step each; from here all of the above
constexpr float kPlayingTempo = 2.0f;  // BPM a click while the song plays: it bends and does not jump
constexpr float kGlide = 125.0f;       // about the values of a knob that glides

constexpr float kLetters = 40.0f;
constexpr float kMover = 200.0f;       // MOD held: a mover's -100% to 100%

}  // namespace app::feel
