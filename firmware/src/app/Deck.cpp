// The deck's out-of-line half: what app/Cards.h promises of it without showing the table.
#include "app/Deck.h"

namespace app {

CardFx CardDef::fx(int i) const {
    if (!mint) return kDeckFx[fx0 + i];
    const MintFx& f = mint[i];
    return CardFx{(CardDo)f.what, (CardTarget)f.target, f.index, f.ramp, f.by, f.arg};
}
const CardDef* deckCard(uint16_t id) {
    return id >= 1 && id <= kDeckCards && kDeck[id - 1].id == id ? &kDeck[id - 1] : nullptr;   // ids run 1..N (deck.py checks)
}

}  // namespace app
