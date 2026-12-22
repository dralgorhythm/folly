#ifndef __APP_MODES_ROWMODE_H
#define __APP_MODES_ROWMODE_H

#include "app/modes/ModeController.h"

namespace app {

// ROW (design 13.1; release review B1): the song, a face of the DECK key. The project's row (app/Row.h) as a list: + and − pick a slot, the
// knobs GROUND and TIMES act on it and LOOP on the row, OK puts a copy of the slot in after it (the first slot is the Ground on show),
// CLEAR takes it out. Bottom row, on the picked slot's Ground: BARS (its length; while it plays, the wrap
// stays a bar line and no step is erased) and TEMPO, SONG or OWN (OWN: the Ground keeps the tempo and swing heard now as its own, and HOME's
// TEMPO and SWING then turn that Ground only; SONG: it follows the project again). Stopped, DECK held and a lane key types that Ground into the slot and moves on (Ui::rowKey). PLAY pressed here
// plays the row from the slot under the cursor (Ui::start). The fourth knob picks a Starter and SHIFT + OK deals it onto the slot's Ground
// (app/Starters.h dealStarter without the kit: the Ground only; the sounds, the hand, the key and the scale stay).
// gfx/pages/Row.cpp draws it as a paper roll, a punched sheet a slot.
class RowMode final : public ModeController {
   public:
    enum Tag : int16_t { SlotGround = B::Mode, SlotTimes, RowLoop, StarterPick, GroundBars, GroundPace };

    explicit RowMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController's eight knobs
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    int cursor() const;             // the slot picked, inside the row (0 for an empty row)
    void writeGround(int ground);   // the slot under the cursor plays `ground` (an empty row, or the cursor past its end: a new slot), and the cursor moves on

   private:
    bool insert(int at, int ground, int times);
    int ground() const;   // the Ground the bottom knobs act on: the picked slot's, or the one on show when the song has no slot
    void deal();   // SHIFT + OK: the Starter under the knob makes the picked slot's Ground (an empty row: the Ground on show)
    Panel& p_;
    uint8_t cursor_ = 0;
    uint8_t starter_ = 0;   // the Starter under the STARTER knob (app/Starters.h kStarters)
};

}  // namespace app

#endif
