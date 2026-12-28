#ifndef __APP_MODES_THEATREKNOBS_H
#define __APP_MODES_THEATREKNOBS_H

#include "app/modes/ModeController.h"

namespace app {

class FxMode;
class MixPages;

// MIX's first page and SCOPE: the lane's eight knobs, or with nine dots + MIX the whole mix's eight, in gold. A turning
// knob changes only once it rests, so letting the key go early never lands the last clicks on the other layer.
class TheatreKnobs final : public ModeController {
   public:
    static constexpr int kKnobs = cap::kPageKnobs;
    TheatreKnobs(Panel& p, FxMode& fx, const MixPages& pages) : p_(p), fx_(fx), pages_(pages) {}

    void turned(int i);
    bool gold() const;   // everything's eight are on show

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool key(Key) override { return false; }

   private:
    static constexpr int kPump = 5;   // the lane's PUMP
    void whyNoPump() const;
    void whyNoDepth() const;

    Panel& p_;
    FxMode& fx_;
    const MixPages& pages_;
};

}   // namespace app

#endif
