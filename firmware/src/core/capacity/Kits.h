// Kits and their alternates held in RAM from the card (app/Kit.h, app/HotSet.h).
#pragma once

namespace cap {

constexpr int kKitBank        = 64;    // kits read from the card at start-up, 3,802 B each (243 KB SDRAM, out of the samples' share)
constexpr int kKitAlts        = 4;     // for one role
constexpr int kKitAltRows     = 128;   // kit and role pairs the card's /FOLLY/KITS/ALTS.TXT may name (1.3 KB SDRAM; the twelve factory kits use 76)
constexpr int kHotSet         = 40;    // alternate sounds held ready for the project's kit: ten roles x kKitAlts (216 B each, 8.6 KB SDRAM)

}  // namespace cap
