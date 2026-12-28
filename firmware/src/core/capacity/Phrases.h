// Phrases held to scroll through, and the file a phrase is read from (app/PhraseBank.h).
#pragma once

namespace cap {

constexpr int kPhraseBank = 160;   // factory, packs' and the card's phrases in SDRAM (83 KB)
constexpr int kPhraseFileBytes =
    16384;   // the largest .mid file read from the card's /PHRASES (whole, at start-up only)

}   // namespace cap
