#ifndef __APP_MODES_MIXERMODE_H
#define __APP_MODES_MIXERMODE_H

#include "app/modes/ModeController.h"

namespace app {

// MIXER: one view since the L11 cut: all ten sounds drawn, the selected lane's level, voices and priority on T1-T3, the master on B4; the MIXER key again goes back. The voices, priority and CPU views left the
// device (design §11.4: a badge comes with U01). Auto-degrade itself (Panel::autoDegrade_, the ladder) is the panel's: the engine reads it, so Ui keeps it.
class MixerMode final : public ModeController {
   public:
    explicit MixerMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool key(Key k) override;

    int sub() const { return 0; }   // (one view; the web state still reads it until X07)

   private:
    Panel& p_;
};

}  // namespace app

#endif
