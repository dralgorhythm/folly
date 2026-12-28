#include "app/Deck.h"

namespace app {

CardFx CardDef::fx(int i) const {
    if (!mint) return kDeckFx[fx0 + i];
    const MintFx& f = mint[i];
    return CardFx{(CardDo)f.what, (CardTarget)f.target, f.index, f.ramp, f.by, f.arg};
}
const CardDef* deckCard(uint16_t id) {
    return id >= 1 && id <= kDeckRun && kDeck[id - 1].id == id ? &kDeck[id - 1]
                                                               : ownCard(kDeck + kDeckRun, kDeckCards - kDeckRun, id);
}

}   // namespace app
