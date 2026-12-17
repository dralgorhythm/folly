#ifndef __APP_MODES_MIXERMODE_H
#define __APP_MODES_MIXERMODE_H

#include "app/modes/ModeController.h"

namespace app {

// MIXER: four views, the MIXER key again cycles them. 1/4 the parts' levels and the master; 2/4 their voices and the cost; 3/4 their priority; 4/4 the CPU and
// the auto-degrade. The view is its view-state. Auto-degrade itself (Panel::autoDegrade_, the ladder) is the panel's: the engine reads it, so Ui keeps it.
class MixerMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { AutoDeg = B::Mode, CpuLoad, DegradeB, CostB };

    explicit MixerMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;
    void cycleView() override;

    int sub() const { return sub_; }   // 0 levels; 1 voices; 2 priority; 3 CPU and degrade

   private:
    Panel& p_;
    int sub_ = 0;
};

}  // namespace app

#endif
