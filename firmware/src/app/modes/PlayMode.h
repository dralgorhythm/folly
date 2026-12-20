#ifndef __APP_MODES_PLAYMODE_H
#define __APP_MODES_PLAYMODE_H

#include "app/modes/ModeController.h"

namespace app {

// PLAY, the main screen: tempo, swing, what plays the lane's sound (synth or sample), the pattern, and the lane's root, level, length and hits. No view-state of its own:
// the lane on screen is the panel's (PanelState::sel). Its keys are the lane-picking ones: the arrows and UP/DOWN walk the lanes, L comes home.
// TEMPO and SWING (shared with PROJECT) and ROOT, LENGTH and HITS (shared with STEP) stay in Ui's switches.
class PlayMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { PlayedBy = B::Mode, PatternSel };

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
