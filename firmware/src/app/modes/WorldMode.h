#ifndef __APP_MODES_WORLDMODE_H
#define __APP_MODES_WORLDMODE_H

#include "app/modes/ModeController.h"

namespace app {

// WORLD (U04, design L5 and 11.3): the world the selected lane taps, its scene on screen (views/WorldView.cpp). Top row: the world's own four
// knobs; bottom row: CYCLE, MISCHIEF, QUANTIZE and the lane's CHANNEL. They edit the slot's setup on the Ground on show, which the sequencer
// latches at the next step (C2). The arrows show the other slot.
// Three bars opens CHOOSE over the scene (B10): the top knobs become WORLD, PRESET, SEED and HEARS (and QUANTIZE its GRID), so a world is picked by looking at it. An
// empty slot is always choosing. Three bars again closes it, and gives the world to the selected lane if no lane plays it yet.
class WorldMode final : public ModeController {
   public:
    enum Tag : int16_t { WorldKnob = B::Mode, Cycle, Mischief, Quantize, Channel, Type, Preset, Seed, Hears, Grid };

    explicit WorldMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    void entered();                 // on opening the page: the selected lane's slot (its SOURCE's, or A)
    int slot() const;               // the slot on show, following the selected lane until the arrows pick the other
    bool laneTaps() const;          // the selected lane plays this slot (so CHANNEL is its own)
    bool choosing() const;
    int gives() const;              // the lane three bars gives this world to, or -1: a lane plays it already, or there is no world

   private:
    void choose(int place);         // the slot's world, at its own defaults, hearing a lane if it needs one
    int hearable(int from, int dir) const;   // the next lane from `from` this slot may hear, or -1
    void done();

    Panel& p_;
    bool choose_ = false;
    int8_t slot_ = 0;
    int8_t forLane_ = -1;           // the lane slot_ was picked for: another lane selected follows its own slot again
};

// A lane's channel on the world it plays: a cell here and on SOURCE.
void describeChannel(const Ground& g, const LaneHead& l, Cell& c);
bool placeChannel(const Ground& g, const LaneHead& l, int& value, int& hi);
void turnChannel(const Ground& g, LaneHead& l, int d);

}  // namespace app

#endif
