#ifndef __APP_MODES_LISTENMODE_H
#define __APP_MODES_LISTENMODE_H

#include "app/Model.h"
#include "app/modes/ModeController.h"

namespace engines { struct ListenPoint; }

namespace app {

// LISTEN (U05 #160, design L8 and 11.3; design-audit 04 S5): the selected lane's four columns, one per listen point its engine names. Top row: DEPTH
// 1-4, each labelled with its point (PITCH, DECAY...); bottom row: FROM 1-4, the source (a world reading, the bar, the beat, Energy, the hit's
// velocity or value). SHIFT + FROM turns that column's sample mode: SMOOTH, PER HIT, PER BAR, skipping what the point does not allow. They edit the
// sound's Listen columns; the audio interrupt reads them every block (audio/Listens.h). One face.
class ListenMode final : public ModeController {
   public:
    enum Tag : int16_t { Depth = B::Mode, From };

    explicit ListenMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    float bar(const Bind& b) const override;

    // The selected lane's engine point `i` (name nullptr: the engine has no such point, or no LISTEN at all: CATHODE and SAMPLE for now).
    const engines::ListenPoint& point(int i) const;
    // What FROM entry `f` reads, for the lane's Ground: "A TENSION", "BAR", "VEL"... (a world slot with no world reads "A -").
    void fromName(int f, Text& out) const;
    static const char* modeName(int mode);   // "SMOOTH", "PER HIT", "PER BAR"

   private:
    Panel& p_;
};

}  // namespace app

#endif
