// Kits and their alternates held in RAM from the card (app/Kit.h, app/HotSet.h).
// A capacity few files size themselves by has its own header here, so raising it rebuilds those files and not the firmware
// (core/Capacity.h has the ones a project's layout or the clock is made of, and the rule).
#pragma once

namespace cap {

constexpr int kKitBank        = 64;    // kits held in RAM (app/Kit.h, C07): read from the card at start-up, 3,484 B each (223 KB SDRAM, out of the samples' share)
constexpr int kKitAlts        = 4;     // a kit's alternates for one role (design 16.7a: 3 to 4; content/kits/factory.json "alts")
constexpr int kKitAltRows     = 128;   // kit and role pairs the card's /FOLLY/KITS/ALTS.TXT may name (the twelve factory kits use 76; 1.3 KB SDRAM)
constexpr int kHotSet         = 40;    // alternate sounds held ready for the project's kit (app/HotSet.h): ten roles x kKitAlts (216 B each, 8.6 KB SDRAM)

}  // namespace cap
