#pragma once
// What the panel remembers while keys are held (Ui's holds_): the knob key, L, a page key that borrowed its page, a verb (C, P, the small
// ring, the dot), and what each has done since it went down. The times are the clock's, in ms. app/KeyFeel.h has how long each hold waits;
// app/UiKeys.cpp reads and writes all of it.
#include <stdint.h>

#include "app/Model.h"
#include "app/PanelState.h"

namespace app {

struct PageSpot {                             // a page as it was: its face, the lock that was open (the step cursor stays where the player left it)
    Mode mode = Mode::Play;
    int page = 0, face = 0, sel = 0, lockPat = 0, lockIdx = 0;
    bool lock = false;
};
struct KeyHolds {
    uint32_t knobAt = 0, groundsAt = 0, deckAt = 0;
    uint32_t infoAt = 0, muteAt = 0, modAt = 0, fxAt = 0;   // when I, M, MOD and FX went down
    int page = 0, soundPage = 0;      // where the knob key went down; the page L left
    int knobPage = 0;                 // the page the knobs behind were tapped to stay on (Ui::spotShown)
    bool knobDown = false, stayed = false;   // the knob key is down; the knobs behind were on show before it went down
    uint8_t others = 0;                  // the knobs it changes on the page on show, a bit each
    Mode mode = Mode::Play;
    bool used = false, opened = false;   // something else was touched while the knob key was down; it opened the level above
    bool grounds = false, homeWaits = false, typed = false, shown = false;   // L is held; HOME comes when it is let go; a Ground was chosen
    PageSpot back, from, fromBack;           // where a page key goes back to; what a held page key covers
    Key borrow = Key::Count, verb = Key::Count, rests = Key::Count;   // a page key held that opened its page; C, P, the small ring or the dot held; one of them that did its job with nine dots, and is still down
    bool borrowUsed = false, verbUsed = false, onLane = false;   // something was used meanwhile; the verb works on a lane key's lane now
    bool ownPage = false;                // a page key went down on its own page: what it does there waits to see whether it is held
    uint16_t worldTaps = 0;              // the lanes sent in or out of the World while it is held, a bit each
    uint32_t worldHolds = 0;             // which hold it is: all of one is one step of UNDO
    LaneHead worldHad[cap::kLanes];      // ... and how each lane was before
    uint32_t borrowAt = 0;
    int lent = 0;                        // the page it opened (Ui::spotShown)
    int front = -1;                      // the sound page the knob key turned over: what lies behind it is on show; -1: none
    bool seen = false;                   // ... and one of those knobs has turned: their own scene is there, until the key is let go
    int8_t rolled = -1;                  // a lane key that went down right after L, C, P, the small ring or the dot
    int8_t spent = -1;                   // the knob that was turning when a borrowed page went
    uint32_t spentAt = 0, verbAt = 0, verbUp = 0, okAt = 0;
    bool okWaits = false;                // three bars is down, and does its work when it comes up or C, P or the small ring didn't follow
    bool verbDid = false, marked = false;   // the held verb has worked on a lane; on what the page marks
    uint32_t pickAt = 0;                 // when + or - went down last, and which of them are down, a bit each
    uint8_t picking = 0;
    uint32_t keptAt = 0;                 // when nine dots and the dot last kept the Ground
    int32_t heardTo = -1;                // the step just read as the dot went down: PRINT keeps what was heard then
    int8_t copied = -1;                  // the lane C has just copied, not said yet
    uint8_t homed = 0;                   // the knobs put back to their start in this hold, a bit each
};

}  // namespace app
