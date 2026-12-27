// How the keys that are held and the eight knobs feel: the times and speeds behind Ui's keys (the bodies are in app/UiKeys.cpp). The key with a knob
// printed on it, bottom left, changes what the knobs do; nine dots changes what the buttons do; three bars is OK; HAND's key holds the cards and L the
// Grounds. Something used while a key is down made it a hold; nothing used, it was a tap. The times below are for a look that must not be a tap, and for
// two keys that go down almost together.
#pragma once
#include <stdint.h>

namespace app::feel {

constexpr uint32_t kTapMs = 350;       // let go sooner, nothing else touched: a tap
constexpr uint32_t kGroundsMs = 250;   // L held this long: the lane keys are the Grounds
constexpr uint32_t kTogetherMs = 80;   // C, P or the small ring this long before a step's key: one press meant
constexpr uint32_t kSlipMs = 150;      // the dot this soon after + or -: a slip of the finger
constexpr uint32_t kSpentMs = 300;     // a knob at rest this long begins a new turn (Ui::turnStrays)
constexpr uint32_t kThoughtMs = 1000;  // a key that acts on release, held this long: thought better of it
constexpr uint32_t kHandOpensMs = 150;  // three bars this soon after C, P or a dot belongs to that hand

// One feel for every knob on every page. A slow click is one step. A quick one is worth a twentieth of the knob, so that a quick turn (24 clicks) crosses
// any knob from end to end, a tempo or a pan; a list of twenty or fewer goes one a click however quick.
constexpr float kTurnSteps = 20.0f;
constexpr float kMostStep = 12.0f;     // in a list of hundreds: more can't be read
constexpr float kSlow = 12.0f, kFast = 28.0f;   // clicks a second: up to here one step each; from here all of the above
constexpr float kPlayingTempo = 2.0f;  // BPM a click while the song plays: it bends and does not jump
constexpr float kGlide = 125.0f;       // about the values of a knob that glides

constexpr float kLetters = 40.0f;
constexpr float kMover = 200.0f;       // MOD held: a mover's -100% to 100%

}  // namespace app::feel
