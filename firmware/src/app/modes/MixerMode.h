#ifndef __APP_MODES_MIXERMODE_H
#define __APP_MODES_MIXERMODE_H

#include "app/modes/MixPages.h"

namespace app {

// MIX (design 5, C4): all ten sounds drawn. Top row acts on the selected lane: LEVEL, PAN, SEND A, SEND B (COLOUR's). Bottom row on the whole mix: MAIN,
// COMP (one amount: the compressor's MIX, and on/off at 0), PUNCH (the FX desk's knob), WIDTH (no master width in the DSP yet: says so). Auto-degrade itself (Panel::autoDegrade_, the ladder) is the panel's: the engine reads it, so Ui keeps it.
class FxMode;

class MixerMode final : public ModeController {
   public:
    // this mode's own knob: COMP's one amount (design 5). PUNCH is the FX desk's own knob, answered by FxMode (one knob, two places)
    enum Tag : int16_t { MixComp = B::Mode + 1 };   // (past FxMode::FxParam, which MIX binds too: PUNCH and the master WIDTH)
    MixerMode(Panel& p, FxMode& fx) : p_(p), fx_(fx), pages_(p, fx) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;

    const MixPages& pages() const { return pages_; }
    int face() const { return pages_.page(); }   // MIX, then its pages
    void setFace(int f) { pages_.open(f); }
    int sub() const { return 0; }   // (one view; the web state still reads it until X07)

   private:
    int compAmount() const;   // COMP: 0 while the compressor is off, else its MIX (0..127)
    Panel& p_;
    FxMode& fx_;
    MixPages pages_;
};

}  // namespace app

#endif
