// Phrases held to scroll through, and the file a phrase is read from (app/PhraseBank.h).
// A capacity few files size themselves by has its own header here, so raising it rebuilds those files and not the firmware
// (core/Capacity.h has the ones a project's layout or the clock is made of, and the rule).
#pragma once

namespace cap {

constexpr int kPhraseBank     = 128;   // phrases held in SDRAM to scroll through (app/PhraseBank.h): factory, packs and the card's (66 KB)
constexpr int kPhraseFileBytes = 16384; // the largest .mid file the card's /PHRASES gives a phrase from (read whole, at start-up only)

}  // namespace cap
