#ifndef __APP_MODES_HARMONYMODE_H
#define __APP_MODES_HARMONYMODE_H

#include "app/Finds.h"
#include "app/Knock.h"
#include "app/modes/ModeController.h"

namespace app {

// HARMONY (H04a, design 14.5, T34): face one of the INFO key, the INFO list (ProjectMode) is face two, FINDS (FindsMode, a staged option) face three. The knobs are field rows: KEY SCALE STACK
// SPREAD, then the Ground's progression RATE LENGTH WANDER ADVANCE (the bar, or a channel of either world, each a stop on the one knob). The keys edit the progression's slots: SHIFT + ◁ ▷ move the slot cursor (◁ ▷
// alone are the faces, T17), + and − step its degree, OK toggles its BORROW, SHIFT + OK the Ground's TURNAROUND. gfx/pages/Info.cpp draws the scale's seven chords and the slots.
class HarmonyMode final : public ModeController {
   public:
    enum Face : uint8_t { HARMONY, LIST,
#if DBOY_KNOCK
        KNOCK,   // the evening shore (app/UiKnock.cpp)
#endif
#if DBOY_FINDS
        FINDS,
#endif
        FACES };
    enum Tag : int16_t { Advance = B::Mode };

    explicit HarmonyMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController's eight knobs
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    int face() const { return face_; }
    void setFace(int f);
    int slot() const;   // the slot cursor, inside the progression's length; on another Ground than the one it was moved on: the first slot
    void writeSlot(int degree, bool borrow = false);   // the slot under the cursor plays `degree` (in key, or borrowed), and the cursor moves on (HARMONY held, stopped: H04b)

   private:
    Panel& p_;
    void toSlot(int s);
    uint8_t face_ = HARMONY, slot_ = 0, ground_ = 0;   // ground_: the Ground slot_ was set on
};

}  // namespace app

#endif
