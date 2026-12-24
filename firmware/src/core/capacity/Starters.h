// The deck's Starters (app/Starters.h), and those that come with a staged option (content/staged).
// Apart from core/Capacity.h, so that an engine or a World doesn't see which options are on and is compiled once.
#pragma once
#ifndef DBOY_RIDE
#error "include app/Staged.h first: without it a staged option's Starters are not counted"
#endif

namespace cap {

constexpr int kStagedStarters = 0      // the Starters that come with a staged option (content/staged):
#if DBOY_BOW
    + 1   // FERRY REEL
#endif
#if DBOY_RIDE
    + 2   // DEPOT CAT, WRONG STOP
#endif
    ;
constexpr int kStarters       = 31 + kStagedStarters;   // the deck's Starters (app/Starters.h): a row each on PROJECTS, after DEMO

}  // namespace cap
