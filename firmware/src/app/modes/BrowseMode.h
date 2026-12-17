#ifndef __APP_MODES_BROWSEMODE_H
#define __APP_MODES_BROWSEMODE_H

#include "app/modes/ModeController.h"

namespace app {

// BROWSE: the list of presets (a synth part) or samples (a sampler part), by category. The category and the row on show are its view-state. The part on
// screen (PanelState::part) and the loaded-preset tags (Panel::loaded_) are the panel's: the other screens read them. The FILE key opens BROWSE from any mode, so it
// stays in Ui::pressKey; here it is the way back.
class BrowseMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { Bank = B::Mode, Category, BrowsePart, Instrument, Scroll, Scroll3, BrowseOk, BrowsePreview };

    explicit BrowseMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    int cat() const { return cat_; }
    int idx() const { return idx_; }
    void setCat(int c) { cat_ = c; }
    void setIdx(int i) { idx_ = i; }
    int count() const;                    // rows in the list on screen
    int item(int row) const;              // preset or sample index of a row (-1: none)
    int catCount() const;
    const char* catName(int c) const;
    void open();                          // FILE: where the sample knobs are, the folder of the lane's sample, on that sample
    void fix();                           // the category and the row made valid for the part on screen (Panel::settle)

   private:
    void catMove(int dir);
    void catStep(int dir);
    void move(int dir);
    void preview();
    void load();

    Panel& p_;
    bool smp_ = false;                    // the part type the category was picked for
    int cat_ = 0, idx_ = 0;
};

}  // namespace app

#endif
