#include "app/modes/TableMode.h"

#include "app/Cards.h"
#include "app/Panel.h"

namespace app {

void TableMode::bindings(Bind b[8]) const {   // count-ok: ModeController's eight knobs
    setBind(b, 0, HandCard);
}

bool TableMode::free(uint16_t id) const {
    const CardDef* d = cardById(id);
    if (!d || d->slot == CardSlot::None) return false;
    const Project& pj = p_.project();
    for (int i = 0; i < cap::kHandSlots; ++i)
        if (i != cursor_ && pj.hand[i] == id) return false;
    return true;
}

// Deck order with "empty" (kNoCard) between the last card and the first: ids run 1..kDeckCards.
uint16_t TableMode::next(uint16_t id, int dir) const {
    const int n = kDeckCards + 1;
    for (int k = 1, at = id <= kDeckCards ? id : 0; k < n; ++k) {
        const int c = ((at + dir * k) % n + n) % n;
        if (c == kNoCard || free((uint16_t)c)) return (uint16_t)c;
    }
    return id;
}

bool TableMode::describe(const Bind& bd, int, Cell& c) const {
    if (bd.id != HandCard) return false;
    const CardDef* d = cardById(p_.project().hand[cursor_]);
    c.label.add("CARD ").num(cursor_ + 1);
    c.value.add(d ? d->name : "-");
    return true;
}

bool TableMode::apply(const Bind& bd, int d) {
    if (bd.id != HandCard) return false;
    Project& pj = p_.project();
    const uint16_t was = pj.hand[cursor_];
    const CardDef* wd = cardById(was);
    if (wd && wd->slot != CardSlot::None && p_.transport().cards.idAt(wd->slot) == was) { p_.say(Toast::LiftCardFirst, wd->name); return true; }   // (a card that is down has moved things: it leaves by CLEAR, which lifts it)
    const uint16_t to = next(was, signOf(d));
    if (to == was) return true;
    pj.hand[cursor_] = to;
    p_.dirty();
    return true;
}

bool TableMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    if (bd.id != HandCard) return false;
    value = p_.project().hand[cursor_];
    lo = 0;
    hi = kDeckCards;
    return true;
}

bool TableMode::key(Key k) {
    Project& pj = p_.project();
    switch (k) {
        case Key::Up: case Key::Down:   // + and −: the hand slot (the list pattern, design 11.2)
            cursor_ = (uint8_t)clampi(cursor_ + (k == Key::Down ? 1 : -1), 0, cap::kHandSlots - 1);
            p_.dirty();
            return true;
        case Key::Ok:   // the slot's card, as its lane key plays it
            p_.playHand(cursor_);
            return true;
        case Key::Clear: {   // the card leaves the hand; down on the table, it lifts first (on the bar while playing)
            const uint16_t id = pj.hand[cursor_];
            const CardDef* d = cardById(id);
            if (!d) { p_.say(Toast::NothingToClear); return true; }
            p_.undoing().name(d->name, true);
            if (d->slot != CardSlot::None && p_.transport().cards.idAt(d->slot) == id) p_.playHand(cursor_);
            pj.hand[cursor_] = kNoCard;
            p_.say(Toast::CardOutOfHand, d->name);
            p_.dirty();
            return true;
        }
        default: return false;
    }
}

}  // namespace app
