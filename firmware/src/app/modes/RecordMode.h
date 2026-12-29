#ifndef __APP_MODES_RECORDMODE_H
#define __APP_MODES_RECORDMODE_H

#include "app/modes/ModeController.h"

namespace app {

// REC's knobs and keys. The panel owns the session (Panel::recSess_).
class RecordMode final : public ModeController {
   public:
    // past the shared tags (Binding.h)
    enum Tag : int16_t { RecSource = B::Mode };

    explicit RecordMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool key(Key k) override;

    void keepTake(bool toLane);   // false: to the file only
    // each main-loop pass: how long BARS is at the tempo heard. True: something to say
    bool pace(Toast& say);
    bool undo();   // drops a take of the dot. False: there is none
    void leave();   // a take is kept, a wait given up, the input off

   private:
    void last();
    bool takesLane(int li, int n, int bars, SliceMap* m, uint32_t landed, int& muted, int& last);
    Panel& p_;
    uint16_t in_ = 0;   // a bit a lane that sounded in the take of FOLLY under way
    uint8_t swing_ = 0;
};

}   // namespace app

#endif
