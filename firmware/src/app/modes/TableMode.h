#ifndef __APP_MODES_TABLEMODE_H
#define __APP_MODES_TABLEMODE_H

#include "app/modes/ModeController.h"

namespace app {

// TABLE (design 13.2; #171): DECK's first face, where the hand is built. + and − move along the ten hand slots, the CARD knob scrolls the
// deck for the slot under the cursor (a card sits in a hand once; Starters are dealt from the song face and are left out), OK plays the
// slot's card as its lane key does (Ui::handKey: lands, or lifts when it is down), CLEAR takes the card out of the hand (a card that is
// down lifts first). The hand is Project::hand: a plain project edit, so UNDO covers it. gfx/pages/Hand.cpp draws it.
class TableMode final : public ModeController {
   public:
    enum Tag : int16_t { HandCard = B::Mode };

    explicit TableMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController's eight knobs
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    int cursor() const { return cursor_; }   // the hand slot picked, 0..cap::kHandSlots-1

   private:
    bool free(uint16_t id) const;       // a card the slot under the cursor may take: a table card that no other hand slot holds
    uint16_t next(uint16_t id, int dir) const;   // the next such card that way in deck order, through "empty"; `id` when there is none
    Panel& p_;
    uint8_t cursor_ = 0;
};

}  // namespace app

#endif
