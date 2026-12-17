#ifndef __APP_MODES_SOUNDMODE_H
#define __APP_MODES_SOUNDMODE_H

#include "app/modes/ModeController.h"

namespace app {

// SOUND: the part's pages (OSC 1 ... GLOBAL), eight knobs a page; or, on a sampler's SLICE page, the slices one by one (SLICE EDIT). The page itself (PanelState::page)
// is the panel's: BROWSE and the back key share it. The slice being edited, and whether the slice knobs are on, are its view-state.
// The page keys open SOUND from any mode, so they stay in Ui::pressKey; the one thing in them that is SOUND's own, the SLICE key again, comes here (pageKey).
// ROOT and the sample knobs' FOLDER (shared with PLAY and STEP) stay in Ui's switches.
class SoundMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { SliceSel = B::Mode, SliceMove, SlicePitch, SliceLevel, SliceRev, SliceOn, SliceSplit, SliceMerge };

    explicit SoundMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;   // SHIFT + OK: save the part's sound as a preset

    int sliceSel() const { return sel_; }
    bool editing() const { return edit_; }   // the slice knobs asked for (they are on when no step lock is open: Ui::sliceEdit)
    // A page key was pressed towards `target`. True: it was the SLICE key again on the SLICE page, and it has turned the slice knobs on. False: it leaves them off.
    bool pageKey(int target);
    void fixSel(int count);                                                           // an undo of the cut: the slice inside the table as it is now
    void resetSel() { sel_ = 0; }                                                     // a sample cut anew

   private:
    Panel& p_;
    bool edit_ = false;
    int sel_ = 0;
};

}  // namespace app

#endif
