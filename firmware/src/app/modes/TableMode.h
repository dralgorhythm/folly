#ifndef __APP_MODES_TABLEMODE_H
#define __APP_MODES_TABLEMODE_H

#include "app/modes/FxMode.h"
#include "app/modes/ModeController.h"

namespace app {

// TABLE (design 13.2; #171): the page HAND, where the hand is built. ◁ and ▷ move along the ten hand slots, the CARD knob scrolls the
// deck for the slot under the cursor (a card sits in a hand once; Starters are dealt from the song face and are left out), OK plays the
// slot's card as its lane key does (Ui::handKey: lands, or lifts when it is down), CLEAR takes the card out of the hand (a card that is
// down lifts first). The hand is Project::hand: a plain project edit, so UNDO covers it. gfx/pages/Hand.cpp draws it.
// Minting (design 13.3): with TEMP held, OK keeps what TEMP holds as a card of the project's own, into the picked slot when it is empty, else
// the first empty one, else it waits in the list. CLEAR twice on a minted card throws it away for good.
// COPY on a minted card holds it (app/Clipboard.h) and PASTE makes it one of this song's own, with this song's next number: the held card
// outlives a load, so that is how a card reaches another song.
class TableMode final : public ModeController {
   public:
    enum Tag : int16_t { HandCard = B::Mode + 90, Lands };   // (past FxMode's, whose FxParam HAND binds too)

    TableMode(Panel& p, FxMode& fx) : p_(p), fx_(fx) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController's eight knobs
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == HandCard; }
    bool gap(const Bind& b, float& g) const override { return fx_.gap(b, g); }
    float bar(const Bind& b) const override { return fx_.bar(b); }
    const void* value(const Bind& b) const override { return fx_.value(b); }
    bool key(Key k) override;

    void pick(int slot) { cursor_ = (uint8_t)slot; }   // (its lane key was pressed: OK and CLEAR are about that card now)
    core::LandGrid lands() const { return lands_; }   // the line a mute, a card and a chord wait for. The instrument's, until it is switched off: the BAR again
    int cursor() const { return cursor_; }   // the hand slot picked, 0..cap::kHandSlots-1

   private:
    static constexpr int kList = 1 + 255 + cap::kMintedCards;   // count-ok: "empty", the deck's cards (a byte's worth at most), the project's own
    int list(uint16_t* ids) const;      // the CARD knob's stops in order: empty, the deck's cards, then the ones this project minted
    bool free(uint16_t id) const;       // a card the slot under the cursor may take: a table card that no other hand slot holds
    uint16_t next(uint16_t id, int dir) const;   // the next such card that way along the list; `id` when there is none
    void toHand(uint16_t id);           // a card just made (minted, or pasted from another song) goes to the hand, says so, and UNDO knows it
    void mint();                        // TEMP held + OK: what TEMP holds becomes a card of the project's own (app/Mint.h)
    bool throwAway(uint16_t id);        // a minted card leaves the project (it is in no hand and not on the table)
    Panel& p_;
    FxMode& fx_;
    uint8_t cursor_ = 0;
    core::LandGrid lands_ = core::LandGrid::Bar;
    uint16_t out_ = kNoMinted;          // the minted card CLEAR just took out of the hand: CLEAR again throws it away
    static constexpr uint16_t kNoMinted = 0;
};

}  // namespace app

#endif
