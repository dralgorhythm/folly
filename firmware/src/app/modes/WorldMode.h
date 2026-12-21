#ifndef __APP_MODES_WORLDMODE_H
#define __APP_MODES_WORLDMODE_H

#include "app/modes/ModeController.h"

namespace app {

// WORLD (U04, design L5 and 11.3): the world the selected lane taps, its scene on screen (views/WorldView.cpp). Top row: the world's own four
// knobs; bottom row: CYCLE, MISCHIEF, QUANTIZE and the lane's CHANNEL. They edit the slot's setup on the Ground on show, which the sequencer
// latches at the next step (C2). The arrows show the other slot. The world's type and seed are SOURCE's (two SHIFT-guarded knobs there).
class WorldMode final : public ModeController {
   public:
    enum Tag : int16_t { WorldKnob = B::Mode, Cycle, Mischief, Quantize, Channel };

    explicit WorldMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    void entered();                 // on opening the page: the selected lane's slot (its SOURCE's, or A)
    int slot() const;               // the slot on show, following the selected lane until the arrows pick the other
    bool laneTaps() const;          // the selected lane plays this slot (so CHANNEL is its own)

   private:
    Panel& p_;
    int8_t slot_ = 0;
    int8_t forLane_ = -1;           // the lane slot_ was picked for: another lane selected follows its own slot again
};

}  // namespace app

#endif
