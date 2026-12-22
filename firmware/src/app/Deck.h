// The deck: every factory card, generated (tools/deck.py writes DeckTable.inc). For the files that name a card by its key or walk the deck;
// landing, lifting and drawing a card need only app/Cards.h.
#pragma once
#include "app/Cards.h"

namespace app {

#include "app/DeckTable.inc"   // constexpr CardDef kDeck[]: generated, never edited by hand

constexpr int kDeckCards = (int)(sizeof(kDeck) / sizeof(kDeck[0]));
static_assert(sizeof(kDeckKeys) / sizeof(kDeckKeys[0]) == kDeckCards, "a key per card");
constexpr bool sameKey(const char* a, const char* b) { return *a == *b && (!*a || sameKey(a + 1, b + 1)); }
constexpr uint16_t cardId(const char* key, int i = 0) {   // a card's id by its deck key ("M01"); kNoCard if there is none
    return i >= kDeckCards ? kNoCard : sameKey(kDeckKeys[i], key) ? kDeck[i].id : cardId(key, i + 1);
}
static_assert(kDeckCards < kMintBase, "the deck's ids stay under the minted ones");

}  // namespace app
