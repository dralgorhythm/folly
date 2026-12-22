// What the screen keeps resident: backdrops and a view's own state.
// A capacity few files size themselves by has its own header here, so raising it rebuilds those files and not the firmware
// (core/Capacity.h has the ones a project's layout or the clock is made of, and the rule).
#pragma once

namespace cap {

constexpr int kBackdrops     = 32;    // world backdrops resident in SDRAM at once (gfx::BackdropShelf): a capacity, not the world count; a pack with more worlds raises it
constexpr int kViewStateBytes = 512;

}  // namespace cap
