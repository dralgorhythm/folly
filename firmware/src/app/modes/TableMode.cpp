#include "app/modes/TableMode.h"

#include "app/Cards.h"
#include "app/Mint.h"
#include "app/Toasts.h"
#include "app/roles/EngineControl.h"
#include "app/Panel.h"
#include "app/Row.h"
#include "app/Deck.h"

namespace app {

void TableMode::bindings(Bind b[8]) const {   // count-ok: ModeController's eight knobs
    p_.ps.knobKey ? FxMode::bindBandBehind(b) : FxMode::bindBand(b);   // (as on HOME)
    setBind(b, 4, HandCard);
    setBind(b, 5, BD::Swing);
    setBind(b, 6, BD::TempRelease);   // how a held TEMP lets go, and on which line (design L12)
    if (p_.ps.knobKey) setBind(b, 7, Lands);   // (behind TEMP LAND: the same question, for a mute, a card and a chord)
    else setBind(b, 7, BD::TempLand);
}

static_assert(kDeckCards <= 255, "TableMode::kList has room for the deck");   // count-ok: the bound kList names

bool TableMode::free(uint16_t id) const {
    const Project& pj = p_.project();
    CardDef own;
    const CardDef* d = cardOf(pj, id, own);
    if (!d || d->slot == CardSlot::None) return false;
    for (int i = 0; i < cap::kHandSlots; ++i)
        if (i != cursor_ && pj.hand[i] == id) return false;
    return true;
}

int TableMode::list(uint16_t* ids) const {
    int n = 0;
    ids[n++] = kNoCard;
    for (int i = 0; i < kDeckCards; ++i) ids[n++] = kDeck[i].id;
    for (const MintedCard& m : p_.project().minted) if (m.id) ids[n++] = m.id;
    return n;
}

// Along the list and round: "empty" sits between the last card and the first.
uint16_t TableMode::next(uint16_t id, int dir) const {
    uint16_t ids[kList];
    const int n = list(ids);
    int at = 0;
    for (int i = 0; i < n; ++i) if (ids[i] == id) at = i;
    for (int k = 1; k < n; ++k) {
        const uint16_t c = ids[((at + dir * k) % n + n) % n];
        if (c == kNoCard || free(c)) return c;
    }
    return id;
}

void TableMode::mint() {
    Project& pj = p_.project();
    const Transport& tp = p_.transport();
    uint16_t id = kNoCard;
    Minted made;
    {
        const AudioHold hold(p_.engine());   // (what TEMP holds is read whole, and the card is there or not for the interrupt)
        made = mintCard(pj, tp.temp, CardCtx{(uint8_t)(tp.pat < cap::kGrounds ? tp.pat : 0), 0, nullptr}, id);
    }
    if (made == Minted::Nothing) { p_.say(Toast::TempHoldsNothing); return; }
    if (made == Minted::Full) { p_.say(Toast::DeckFull, cap::kMintedCards); return; }
    toHand(id);
}

void TableMode::toHand(uint16_t id) {
    Project& pj = p_.project();
    const MintedCard* m = mintedById(pj, id);
    p_.undoing().name(m->name, true);
    int to = pj.hand[cursor_] == kNoCard ? cursor_ : -1;
    for (int i = 0; to < 0 && i < cap::kHandSlots; ++i) if (pj.hand[i] == kNoCard) to = i;
    if (to >= 0) pj.hand[to] = id;   // (a full hand: it waits in the list)
    p_.say(Toast::Minted, m->name);
    p_.dirty();
}

bool TableMode::throwAway(uint16_t id) {
    Project& pj = p_.project();
    const CardTable& table = p_.transport().cards;
    MintedCard* m = nullptr;
    for (MintedCard& x : pj.minted) if (x.id == id && id) m = &x;
    if (!m) return false;
    Str<sizeof(MintedCard::name)> name(m->name);
    for (int s = 0; s < kTableSlots; ++s)
        if (table.idAt((CardSlot)s) == id || table.slot((CardSlot)s).covered == id) { p_.say(Toast::LiftCardFirst, name.c_str()); return true; }
    if (rowPlaysCard(pj, id) >= 0) { p_.say(Toast::SongPlaysCard); return true; }   // (as a factory card can't go: the song would name nothing)
    p_.undoing().name(name.c_str(), true);
    {
        const AudioHold hold(p_.engine());
        *m = MintedCard{};
    }
    for (uint16_t& h : pj.hand) if (h == id) h = kNoCard;
    p_.say(Toast::CardGone, name.c_str());
    p_.dirty();
    return true;
}

bool TableMode::describe(const Bind& bd, int, Cell& c) const {
    if (fx_.describeBand(bd, c)) return true;
    if (bd.id == Lands) {
        c.label.add("LANDS");
        c.value.add(lands_ == core::LandGrid::Bar ? "BAR" : lands_ == core::LandGrid::Beat ? "BEAT" : "16TH");
        return true;
    }
    if (bd.id != HandCard) return false;
    CardDef own;
    const CardDef* d = cardOf(p_.project(), p_.project().hand[cursor_], own);
    c.label.add("CARD ").num(cursor_ + 1);
    c.value.add(d ? d->name : "-");
    return true;
}

bool TableMode::apply(const Bind& bd, int d) {
    if (fx_.applyBand(bd, d)) return true;
    if (bd.id == Lands) {
        lands_ = (core::LandGrid)clampi((int)lands_ + signOf(d), (int)core::LandGrid::Step, (int)core::LandGrid::Bar);
        p_.dirty();
        return true;
    }
    if (bd.id != HandCard) return false;
    Project& pj = p_.project();
    const uint16_t was = pj.hand[cursor_];
    CardDef own;
    const CardDef* wd = cardOf(pj, was, own);
    out_ = kNoMinted;
    if (wd && wd->slot != CardSlot::None && p_.transport().cards.idAt(wd->slot) == was) { p_.say(Toast::LiftCardFirst, wd->name); return true; }   // (a card that is down has moved things: it leaves by CLEAR, which lifts it)
    const uint16_t to = next(was, signOf(d));
    if (to == was) return true;
    pj.hand[cursor_] = to;
    p_.dirty();
    return true;
}

bool TableMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    if (bd.id == Lands) { value = (int)lands_; lo = 0; hi = (int)core::LandGrid::Bar; return true; }
    if (bd.id != HandCard) return false;
    uint16_t ids[kList];
    const int n = list(ids);
    value = 0;
    for (int i = 0; i < n; ++i) if (ids[i] == p_.project().hand[cursor_]) value = i;
    lo = 0;
    hi = n - 1;
    return true;
}

bool TableMode::key(Key k) {
    Project& pj = p_.project();
    const uint16_t out = out_;
    out_ = kNoMinted;   // (any other key: the card CLEAR took out stays in the list)
    switch (k) {
        case Key::Left: case Key::Right: {   // the hand slot, and its ends are ends
            const int to = cursor_ + (k == Key::Right ? 1 : -1);
            if (to < 0 || to >= cap::kHandSlots) p_.say(to < 0 ? Toast::LineStart : Toast::LineEnd);
            else cursor_ = (uint8_t)to;
            p_.dirty();
            return true;
        }
        case Key::Ok:   // the slot's card, as its lane key plays it; with TEMP held, a card is minted
            if (tempByHand(p_.transport().temp)) mint();
            else p_.playHand(cursor_);
            return true;
        case Key::Clear: {   // the card leaves the hand; down on the table, it lifts first (on the bar while playing)
            const uint16_t id = pj.hand[cursor_];
            CardDef own;
            const CardDef* d = cardOf(pj, id, own);
            if (!d) {   // an empty slot: CLEAR again on the minted card it just took out throws that away
                if (!out) { p_.say(Toast::NothingToClear); return true; }
                if (throwAway(out)) out_ = mintedById(pj, out) ? out : kNoMinted;   // (still down: it waits for its lift)
                return true;
            }
            Str<24> name(d->name);   // count-ok: a card's name, kept past the change (a minted one's lives in the project)
            p_.undoing().name(name.c_str(), true);
            if (d->slot != CardSlot::None && p_.transport().cards.idAt(d->slot) == id) p_.playHand(cursor_);
            pj.hand[cursor_] = kNoCard;
            if (isMinted(id)) out_ = id;
            p_.say(Toast::CardOutOfHand, name.c_str());
            p_.dirty();
            return true;
        }
        case Key::Copy: {   // the minted card under the cursor is held, for PASTE here or in another song (SHIFT: the Ground's, as everywhere)
            const MintedCard* m = mintedById(pj, pj.hand[cursor_]);
            if (!m) { p_.say(Toast::CopiesOwnCards); return true; }
            p_.clipboard().putCard(*m);
            p_.say(Toast::CardCopied, m->name);
            return true;
        }
        case Key::Paste: {   // the held card becomes one of this song's own, in the hand as a mint is
            if (!p_.clipboard().hasCard()) { p_.say(Toast::NoCardCopied); return true; }
            uint16_t id = kNoCard;
            Minted made;
            {
                const AudioHold hold(p_.engine());   // (the card is there or not for the interrupt)
                made = mintCopy(pj, p_.clipboard().card(), id);
            }
            if (made != Minted::Made) { p_.say(Toast::DeckFull, cap::kMintedCards); return true; }
            toHand(id);
            return true;
        }
        default: return false;
    }
}

}  // namespace app
