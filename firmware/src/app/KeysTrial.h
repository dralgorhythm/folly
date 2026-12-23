// A trial of other shift keys (option DBOY_KEYS_TRIAL, off: the keys are as app/KeyMap.h has them). The key with a knob printed on it, bottom left,
// changes what the knobs do, nine dots changes what the buttons do, three bars is OK, and the double ring holds the cards. The page chooses while it runs,
// so the ways can be played one after the other: Ui::setKeys. The bodies are in app/UiKeysTrial.cpp.
#pragma once
#include <stdint.h>

#ifndef DBOY_KEYS_TRIAL
#define DBOY_KEYS_TRIAL 0
#endif

namespace app::keytrial {

enum Trial : uint8_t {
    kNew = 1,          // the knob key is the knobs' shift, nine dots the buttons'
    kBarsUp = 2,       // ... and three bars still goes up a level and down, so the knob key shows it only while held
    kCardsOnKnob = 4   // ... and the knob key + a lane key still plays a card, so the double ring keeps the Grounds and L is only HOME
};
constexpr uint32_t kTapMs = 350;       // let go sooner, with nothing else touched: a tap
constexpr uint32_t kGroundsMs = 250;   // L held this long: the lane keys are the Grounds (a lane key rolled onto a quick L still plays its lane)
constexpr uint32_t kSpentMs = 300;     // a borrowed page let go in the middle of a turn: that knob does nothing until it has rested this long
constexpr uint32_t kThoughtMs = 1000;  // P, the small ring or the dot held this long with nothing used: the player thought better of it
constexpr uint32_t kAgainMs = 4000;    // nine dots and the small ring: the second press empties the Ground this long after the first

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

}  // namespace app::keytrial
