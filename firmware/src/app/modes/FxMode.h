#ifndef __APP_MODES_FXMODE_H
#define __APP_MODES_FXMODE_H

#include "app/modes/ModeController.h"

namespace app {

// FX: one list page of six views (SENDS, AMP, DELAY, ...); UP and DOWN pick the view and the knobs are its (design 11.2). The view is its view-state; the part on screen (PanelState::part) is the panel's. With a step
// lock open only SENDS and AMP are on offer, and only for the lane's own part. The FX key opens FX from any mode, so that half stays in Ui::pressKey (it
// calls entered()); the FX key again goes home.
class FxMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { FxParam = B::Mode, FxLane };

    explicit FxMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;

    int view() const { return view_; }   // FxView
    void fix();                          // a lock on the FX screen is for its lane's part and the two views that can hold one (Panel::settle)
    void entered();                      // the FX key from another mode: the lock's part and views, and the toast that names the view

   private:
    void announce();
    void lockView();
    bool sendUsedElsewhere(int e) const;
    int lockKey(int arg) const;   // the knob's key in the Ground's lock pool (-1: it does not lock)
    void reset();

    Panel& p_;
    int view_ = 0;
};

}  // namespace app

#endif
