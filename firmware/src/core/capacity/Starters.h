// The deck's Starters (app/Starters.h), and those that come with a staged option (content/staged).
// Apart from core/Capacity.h, so that an engine or a World doesn't see which options are on and is compiled once.
#pragma once

namespace cap {

constexpr int kStagedStarters = 0      // the Starters that come with a staged option (content/staged):
#if DBOY_BOW
    + 1   // FERRY REEL
#endif
    ;
constexpr int kStarters       = 33 + kStagedStarters;   // the deck's Starters (app/Starters.h): a row each on PROJECTS, after DEMO

}  // namespace cap
