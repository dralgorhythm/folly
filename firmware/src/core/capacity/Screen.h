// What the screen keeps resident: backdrops and a view's own state.
#pragma once

namespace cap {

constexpr int kBackdrops     = 82;    // world backdrops resident in SDRAM at once (gfx::BackdropShelf), not the world count: a pack with more worlds raises it
constexpr int kViewStateBytes = 512;

}  // namespace cap
