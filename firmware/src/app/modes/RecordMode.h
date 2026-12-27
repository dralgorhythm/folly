#ifndef __APP_MODES_RECORDMODE_H
#define __APP_MODES_RECORDMODE_H

#include "app/modes/ModeController.h"

namespace app {

// REC: the input settings (source, gain, capture, threshold...) and the take. The session itself (Panel::recSess_: settings, the take, the meter, the input) is a
// service the panel owns — the REC key, the screen and the main loop's poll all reach it — so it stays there; this is what the screen's knobs and keys do with it.
// The REC key opens REC from any mode, so that half stays in Panel::keyDown; on the screen it is key(): start, stop, or start over. ADD and MUTE do nothing here:
// they act on the lane, and a slip of the finger should not change the project.
class RecordMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { RecSource = B::Mode };

    explicit RecordMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool key(Key k) override;

    void keepTake(bool toLane);   // OK (to the lane that plays the part, if it is a sampler's) or off the screen (to the file only)
    bool pace(Toast& say);        // each pass of the main loop: how long BARS is now, at the tempo heard. True: something to say
    void leave();                 // off the REC screen: a take is kept, a wait given up, the input off

   private:
    bool takesLane(int li, int n, int bars, SliceMap* m, uint32_t landed, int& muted, int& last);
    Panel& p_;
    uint16_t in_ = 0;     // the lanes that sounded in the take of FOLLY under way, a bit each
    uint8_t swing_ = 0;   // SWING as it was taken
};

}  // namespace app

#endif
