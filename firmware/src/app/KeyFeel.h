// How the keys that are held and the eight knobs feel: the times and speeds behind Ui's keys (the bodies are in app/UiKeys.cpp). The key with a knob
// printed on it, bottom left, changes what the knobs do; nine dots changes what the buttons do; three bars is OK; DECK's key holds the cards and L the
// Grounds. Something used while a key is down made it a hold; nothing used, it was a tap. The times below are for a look that must not be a tap, and for
// two keys that go down almost together.
#pragma once
#include <stdint.h>

namespace app::feel {

constexpr uint32_t kTapMs = 350;       // let go sooner, with nothing else touched: a tap
constexpr uint32_t kGroundsMs = 250;   // L held this long: the lane keys are the Grounds (a lane key rolled onto a quick L still plays its lane)
constexpr uint32_t kTogetherMs = 80;   // C, P or the small ring this long before a step's key: two fingers that meant one press, and the step was held first
constexpr uint32_t kSpentMs = 300;     // a borrowed page let go in the middle of a turn: that knob does nothing until it has rested this long
constexpr uint32_t kThoughtMs = 1000;  // a key that acts on its release, held this long with nothing used: the player thought better of it
constexpr uint32_t kAgainMs = 4000;    // nine dots and the small ring: the second press empties the Ground this long after the first
constexpr uint32_t kHandOpensMs = 150;  // three bars this soon after C, P or the small ring let go is the same press, not one of its own

// One feel for every knob on every page. A slow click is one step. A quick one is worth a twentieth of the knob, so that a quick turn (24 clicks) crosses
// any knob from end to end, a tempo or a pan; a list of twenty or fewer goes one a click however quick. The knob key held on a page with no level above
// makes every click a quick one.
constexpr float kTurnSteps = 20.0f;
constexpr float kMostStep = 12.0f;     // ... in a list of hundreds: no more than this, or it could not be read as it goes by
constexpr float kSlow = 12.0f, kFast = 28.0f;   // clicks a second: up to here one step each; from here all of the above (a turn in under a second)
constexpr float kPlayingTempo = 2.0f;  // TEMPO turned quickly while the song plays: BPM a click, so that it bends and does not jump
constexpr float kGlide = 125.0f;       // the values of a knob that glides, about

constexpr float kLetters = 40.0f;       // a name's letters
constexpr float kMover = 200.0f;       // MOD held and any knob: how far a mover goes, -100% to 100%

}  // namespace app::feel
