#pragma once
// What the panel remembers while keys are held (Ui's holds_). Times are ms; app/KeyFeel.h has how long each hold waits.
// A verb is C, P, the small ring or the dot.
#include <stdint.h>

#include "app/Model.h"
#include "app/PanelState.h"

namespace app {

struct PageSpot {
    Mode mode = Mode::Play;
    int page = 0, face = 0, sel = 0, lockPat = 0, lockIdx = 0;
    bool lock = false;
};
struct KeyHolds {
    uint32_t knobAt = 0, groundsAt = 0, deckAt = 0;
    uint32_t infoAt = 0, muteAt = 0, modAt = 0, fxAt = 0;   // when each key went down
    int page = 0, soundPage = 0;   // the page the knob key went down on; the page L left
    int knobPage = 0;   // the page whose knobs behind were tapped to stay (Ui::spotShown)
    bool knobDown = false, stayed = false;   // stayed: the knobs behind were on show already
    static constexpr uint16_t kLeaps = 1u << 8;
    // a bit for each knob the knob key changes on this page; kLeaps: one goes farther with it
    uint16_t others = 0;
    Mode mode = Mode::Play;
    // something else was touched in the hold; it opened the level above
    bool used = false, opened = false;
    // L is held; HOME waits for its release; a Ground was chosen
    bool grounds = false, homeWaits = false, typed = false, shown = false;
    PageSpot back, from, fromBack;   // where a page key goes back to; what a held one covers
    // the page key and the verb (C, P, the small ring or the dot) held; a verb used with nine dots and still down
    Key borrow = Key::Count, verb = Key::Count, rests = Key::Count;
    // used in its hold; the verb now works on a lane key's lane
    bool borrowUsed = false, verbUsed = false, onLane = false;
    // a page key went down on its own page: it acts once we know if it is held
    bool ownPage = false;
    uint16_t worldTaps = 0;   // lanes sent in or out of the World in this hold, a bit each
    uint32_t worldHolds = 0;   // one hold is one step of UNDO
    LaneHead worldHad[cap::kLanes];   // before the hold
    uint32_t borrowAt = 0;
    int lent = 0;   // the page `borrow` opened (Ui::spotShown)
    int front = -1;   // the sound page the knob key turned over; -1: none
    bool seen = false;   // one of those knobs turned: their scene shows until the key is let go
    int8_t rolled = -1;   // a lane key pressed right after L or a verb
    uint32_t verbAt = 0, verbUp = 0, okAt = 0;
    bool okWaits = false;   // three bars is down: acts on release, or when no verb followed
    bool verbDid = false, marked = false;   // the verb worked on a lane; on what the page marks
    uint32_t pickAt = 0;   // pickAt: when + or - last went down; picking: which are down, a bit each
    uint8_t picking = 0;
    uint32_t madeAt = 0;   // when nine dots with P or the dot last made a Ground
    int32_t heardTo = -1;   // the last step read as the dot went down: PRINT keeps what was heard up to it
    int8_t copied = -1;   // lane C copied, not said yet
    uint8_t homed = 0;   // knobs reset in this hold, a bit each
};

}   // namespace app
