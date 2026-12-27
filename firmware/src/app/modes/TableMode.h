#ifndef __APP_MODES_TABLEMODE_H
#define __APP_MODES_TABLEMODE_H

#include "app/modes/FxMode.h"
#include "app/modes/ModeController.h"

namespace app {

// HAND, where the hand is built (Project::hand). CARD scrolls the deck for the slot under the cursor: a card sits in a hand once, and
// Starters are left out. A card that is down on the table lifts before CLEAR takes it out.
// Minting: with TEMP held, OK keeps what TEMP holds as a card of the project's own, in the picked slot or the first empty one, else it waits in the list. CLEAR
// twice throws one away for good. COPY's card outlives a load, so PASTE can bring it to another song, with that song's next number.
class TableMode final : public ModeController {
   public:
    enum Tag : int16_t { HandCard = B::Mode + 90, Lands };   // (past FxMode's, whose FxParam HAND binds too)

    TableMode(Panel& p, FxMode& fx) : p_(p), fx_(fx) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == HandCard; }
    bool gap(const Bind& b, float& g) const override { return fx_.gap(b, g); }
    float bar(const Bind& b) const override { return fx_.bar(b); }
    const void* value(const Bind& b) const override { return fx_.value(b); }
    bool key(Key k) override;

    void pick(int slot) { cursor_ = (uint8_t)slot; }   // its lane key was pressed: OK and CLEAR are about that card now
    core::LandGrid lands() const { return lands_; }   // the line a mute, a card and a chord wait for. The instrument's, until it is switched off: the BAR again
    int cursor() const { return cursor_; }

   private:
    static constexpr int kList = 1 + 255 + cap::kMintedCards;   // empty, the deck's cards (a byte's worth at most), the project's own
    int list(uint16_t* ids) const;      // the CARD knob's stops, in that order
    bool free(uint16_t id) const;       // a table card that no other hand slot holds
    uint16_t next(uint16_t id, int dir) const;   // the next free one that way; `id`: there is none
    void toHand(uint16_t id);           // one just made; says so, and names it for UNDO
    void mint();                        // app/Mint.h
    bool throwAway(uint16_t id);
    Panel& p_;
    FxMode& fx_;
    uint8_t cursor_ = 0;
    core::LandGrid lands_ = core::LandGrid::Bar;
    uint16_t out_ = kNoMinted;          // the minted card CLEAR just took out: CLEAR again throws it away
    static constexpr uint16_t kNoMinted = 0;
};

}  // namespace app

#endif
