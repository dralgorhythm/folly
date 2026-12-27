#ifndef __APP_MODES_MIXERMODE_H
#define __APP_MODES_MIXERMODE_H

#include "app/modes/MixPages.h"
#include "app/modes/TheatreKnobs.h"

namespace app {

// MIX: the paper theatre (TheatreKnobs), and the pages beside it (MixPages), one for each thing that is done to every lane. This mode keeps which is on show
// and answers for the one knob both have, COMP's one amount.
class FxMode;

class MixerMode final : public ModeController {
   public:
    // COMP's one amount: the compressor's MIX, and off at 0. The rest are the mix's own values, answered by FxMode
    enum Tag : int16_t { MixComp = B::Mode + 1 };   // (past FxMode::FxParam, which MIX binds too)
    MixerMode(Panel& p, FxMode& fx) : p_(p), fx_(fx), pages_(p, fx), theatre_(p, fx, pages_) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    const void* value(const Bind& b) const override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;
    void turnOver(bool on) { pages_.turnOver(on); }

    const MixPages& pages() const { return pages_; }
    void level(bool on) { pages_.level(on); }   // (app/KeyFeel.h)
    int face() const { return pages_.page() - pages_.run().first; }   // among the pages behind its key
    void open(int page) { pages_.open(page); }   // a MixPages::Page
    void step(int way) { pages_.step(way); }
    TheatreKnobs* theatre() { return pages_.beside() ? nullptr : &theatre_; }   // null: another page is on show
    const TheatreKnobs* theatre() const { return pages_.beside() ? nullptr : &theatre_; }
    bool laneKnob(int i) const { return pages_.over() ? pages_.page() == MixPages::Eq : pages_.beside() ? MixPages::laneKnob(pages_.page(), i) : !theatre_.gold(); }   // the lane's own: held lanes turn it together
    int sub() const { return 0; }   // (one view; the web state still reads it until X07)

   private:
    int compAmount() const;   // COMP: 0 while the compressor is off, else its MIX (0..127)
    Panel& p_;
    FxMode& fx_;
    MixPages pages_;
    TheatreKnobs theatre_;
};

}  // namespace app

#endif
