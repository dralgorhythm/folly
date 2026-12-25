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
// Whose a card's number is. Main's cards run 1..kDeckRun, each on the place of its number. A build that is not main's adds its own after them,
// numbered from the range kept for that (tools/id_ranges.py CARDS_KEPT), in any order, so a song of one build never names another build's
// card. deckCard (Deck.cpp) reads the run by place and searches the rest; on main the run is the whole deck, and nothing is searched.
constexpr int deckRun(const CardDef* deck, int n) {
    int i = 0;
    while (i < n && deck[i].id == i + 1) ++i;
    return i;
}
constexpr int kDeckRun = deckRun(kDeck, kDeckCards);
constexpr const CardDef* ownCard(const CardDef* own, int n, uint16_t id) {   // among a build's own cards, by search
    for (int i = 0; i < n; ++i)
        if (own[i].id == id) return &own[i];
    return nullptr;
}
constexpr bool underMints(const CardDef* deck, int n) {
    for (int i = 0; i < n; ++i)
        if (isMinted(deck[i].id)) return false;
    return true;
}
static_assert(kDeckCards < kMintBase && underMints(kDeck, kDeckCards), "the deck's ids stay under the minted ones");

}  // namespace app
