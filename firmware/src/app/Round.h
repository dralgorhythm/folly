// A Round (P07 #172; design sections 6 and 13.1): a numbered, shuffled song. Dealing one writes the project's song row (app/Row.h): Grounds that
// have something in them, on an arc (opening, build, peak, break, build, peak, end), lanes that come in and go out on phrase lines, FILL rising
// into the peaks, and cards that land and lift. What it leaves is an ordinary song: the row's player plays it, and it is edited, saved, exported
// and undone like one. The same project and the same number give the same song.
#pragma once
#include <stdint.h>

#include "app/Model.h"

namespace app {

constexpr Range kRoundNumber{1, 99};   // count-ok: the knob's numbers, no storage is sized by them

// Round `number` becomes the project's song. False, and nothing changes: no lane that sounds plays on any Ground. Main loop only, on a copy the
// interrupt does not read (app::Panel deals on the card's draft, then copies the row): it tries each card on `pj` and takes it home again.
bool dealRound(Project& pj, int number);

}  // namespace app
