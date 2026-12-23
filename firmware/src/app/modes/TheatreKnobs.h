#ifndef __APP_MODES_THEATREKNOBS_H
#define __APP_MODES_THEATREKNOBS_H

#include "app/modes/ModeController.h"

namespace app {

class FxMode;

// MIX's first page: eight knobs of the lane picked, in its colour, and behind them, while the knob key is held, eight of everything, in gold. A knob that is
// turning stays what it is until it has rested, so the knob key let go a moment early never lands the last clicks on the other layer.
class TheatreKnobs final : public ModeController {
   public:
    static constexpr int kKnobs = 8;   // count-ok: the panel's
    static constexpr uint32_t kRestMs = 300;

    TheatreKnobs(Panel& p, FxMode& fx) : p_(p), fx_(fx) {}

    bool settle(uint32_t now, bool shift);   // which layer each knob is on; true: one changed
    void turned(int i, uint32_t now);
    bool gold(int i) const { return gold_ >> i & 1; }
    int turnedLast() const { return last_; }   // the gold knob turned last

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool key(Key k) override;   // the ones that stay here; SHIFT + the three bars is MixerMode's

    int pageOf() const;   // MixPages::Page of that knob, or 0: it has none

   private:
    static constexpr int kPump = 5;   // count-ok: the lane's PUMP, the second of the lower row
    void whyNoPump() const;
    void whyNoDepth() const;

    Panel& p_;
    FxMode& fx_;
    uint32_t at_[kKnobs] = {};
    uint8_t gold_ = 0, turning_ = 0;
    int8_t last_ = 0;   // FILTER, until one is turned
};

}  // namespace app

#endif
