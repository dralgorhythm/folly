// What the screen keeps resident: backdrops and a view's own state.
#pragma once

namespace cap {

// world backdrops resident in SDRAM at once (gfx::BackdropShelf): a pack with more worlds raises it
constexpr int kBackdrops = 84;
constexpr int kViewStateBytes = 512;

}   // namespace cap
