#ifndef __APP_MODES_PLAYMODE_H
#define __APP_MODES_PLAYMODE_H

#include "app/modes/ModeController.h"

namespace app {

// PLAY (HOME), the main screen: tempo, swing, the Ground's ENERGY and the MAIN level (design 5; P03 FILL), and the lane's root, level, length and hits.
// The sound's engine is swapped from FILE; the Ground from SHIFT + the arrows. No view-state of its own:
// the lane on screen is the panel's (PanelState::sel). Its keys are the lane-picking ones: the arrows and UP/DOWN walk the lanes, L comes home.
// TEMPO and SWING (shared with PROJECT) and ROOT, LENGTH and HITS (shared with STEP) stay in Ui's switches.
class PlayMode final : public ModeController {
   public:
    explicit PlayMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

   private:
    Panel& p_;
};

}  // namespace app

#endif
