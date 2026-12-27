#ifndef __APP_MODES_THEATREKNOBS_H
#define __APP_MODES_THEATREKNOBS_H

#include "app/modes/ModeController.h"

namespace app {

class FxMode;

// MIX's first page and SCOPE: the lane's eight knobs, and behind them, while the knob key is held, eight of everything, in gold. A knob that is turning stays
// what it is until it has rested, so the key let go early never lands the last clicks on the other layer.
class TheatreKnobs final : public ModeController {
   public:
    static constexpr int kKnobs = 8;
    static constexpr uint32_t kRestMs = 300;

    TheatreKnobs(Panel& p, FxMode& fx) : p_(p), fx_(fx) {}

    bool settle(uint32_t now, bool shift);   // true: a knob changed layer
    void turned(int i, uint32_t now);
    bool gold(int i) const { return gold_ >> i & 1; }

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool key(Key k) override;

   private:
    static constexpr int kPump = 5;   // the lane's PUMP
    void whyNoPump() const;
    void whyNoDepth() const;

    Panel& p_;
    FxMode& fx_;
    uint32_t at_[kKnobs] = {};
    uint8_t gold_ = 0, turning_ = 0;
};

}  // namespace app

#endif
