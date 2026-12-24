// The knock, FINDS and the other staged pages, on or off: the one place that says so for a build that doesn't (the host tests; firmware/CMakeLists.txt always does).
// A file with an #if on one of these includes this, or a header that does: without it the #if is quietly false.
#pragma once

#ifndef DBOY_KNOCK
#define DBOY_KNOCK 0   // app/Knock.h, staged (docs/board_checks/knock.md)
#endif
#ifndef DBOY_FINDS
#define DBOY_FINDS 0   // app/Finds.h, staged (docs/board_checks/finds.md)
#endif
#ifndef DBOY_RIDE
#define DBOY_RIDE 0    // a lane reads its steps in a World's order (worlds/World.h `ride`), staged (docs/board_checks/ride.md)
#endif
#ifndef DBOY_HOUSE
#define DBOY_HOUSE 1   // STEP as a house (gfx/pages/House.cpp, app/modes/StepHouse.cpp), staged (docs/board_checks/house.md)
#endif
#define DBOY_PORCH (DBOY_KNOCK && DBOY_FINDS)   // what the shore shows once everything is found: it takes both
