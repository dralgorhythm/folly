// The deck's out-of-line half: what app/Cards.h promises of it without showing the table.
#include "app/Deck.h"

namespace app {

CardFx CardDef::fx(int i) const {
    if (!mint) return kDeckFx[fx0 + i];
    const MintFx& f = mint[i];
    return CardFx{(CardDo)f.what, (CardTarget)f.target, f.index, f.ramp, f.by, f.arg};
}
const CardDef* deckCard(uint16_t id) {
    // main's own by place (they run 1..kDeckRun: deck.py checks), a build's own by search. Written against kDeck by name: main's image is then byte for byte what it was
    return id >= 1 && id <= kDeckRun && kDeck[id - 1].id == id ? &kDeck[id - 1] : ownCard(kDeck + kDeckRun, kDeckCards - kDeckRun, id);
}

}  // namespace app
