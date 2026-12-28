// A Round: a numbered, shuffled song, written into the project's song row (app/Row.h) as an ordinary one. The same
// project and number give the same song.
#pragma once
#include <stdint.h>

#include "app/Model.h"

namespace app {

constexpr Range kRoundNumber{1, 99};

// False, and nothing changes: no lane that sounds plays on any Ground. Main loop only, on a copy the interrupt does not
// read: it tries each card on `pj` and takes it home again.
bool dealRound(Project& pj, int number);

}   // namespace app
