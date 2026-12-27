#ifndef __APP_MODES_THEATREKNOBS_H
#define __APP_MODES_THEATREKNOBS_H

#include "app/modes/ModeController.h"

namespace app {

class FxMode;
class MixPages;

// MIX's first page and SCOPE beside it: eight knobs of the lane picked, in its colour, and behind PAN, LOW and HIGH its WIDTH and the corners of its tone;
// with nine dots and MIX the same eight of everything, in gold.
class TheatreKnobs final : public ModeController {
   public:
    static constexpr int kKnobs = 8;   // count-ok: the panel's
    TheatreKnobs(Panel& p, FxMode& fx, const MixPages& pages) : p_(p), fx_(fx), pages_(pages) {}

    void turned(int i);
    bool gold() const;   // everything's eight are on show

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool key(Key k) override;

   private:
    static constexpr int kPump = 5;   // count-ok: the lane's PUMP, the second of the lower row
    void whyNoPump() const;
    void whyNoDepth() const;

    Panel& p_;
    FxMode& fx_;
    const MixPages& pages_;
};

}  // namespace app

#endif
