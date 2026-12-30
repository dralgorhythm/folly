#ifndef __APP_MODES_RECORDMODE_H
#define __APP_MODES_RECORDMODE_H

#include "app/modes/ModeController.h"

namespace app {

// What Folly may listen to (Project::hears): 0 LINE IN, or a lane from 1 that doesn't itself play what Folly hears.
bool hearsLane(const Project& pj, int lane);
int hearsTurned(const Project& pj, int at, int by, int top);   // `by` detents on, over the lanes it may not hear

// REC's knobs and keys. The panel owns the session (Panel::recSess_).
class RecordMode final : public ModeController {
   public:
    // past the shared tags (Binding.h)
    enum Tag : int16_t { RecSource = B::Mode, RecMakes, RecLimit };

    explicit RecordMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool key(Key k) override;

    void keepTake(bool toLane);   // false: to the file only
    // each main-loop pass: what a take is of now, and how long BARS is at the tempo heard. True: something to say
    bool pace(Toast& say);
    // three lanes a take would go to now, the low one first. False: too few, or the take has more bars than a lane
    bool lands(int8_t lane[3], bool& taken) const;
    int heardLane() const;   // the lane HEARS names, from 1. 0: none, or a song without one landed during the take
    bool undo();   // drops a take of the dot. False: there is none
    void leave();   // a take is kept, a wait given up, the input off

   private:
    void last();
    void hearsMore(int by);
    bool takesLane(int li, int n, int bars, SliceMap* m, uint32_t mine, uint32_t landed, int& muted, int& last);
    int barsNow() const;
    bool lanesFor(int8_t lane[3], bool& taken) const;
    SpreadRoom* toldApart(int n, int bars);
    Panel& p_;
    uint16_t in_ = 0;   // a bit a lane that sounded in the take of FOLLY under way, or the lane it is of
    uint8_t before_ = 0;   // Project::hears when the knob began to turn, for FOLLY
    uint32_t turnedMs_ = 0;
    int16_t whole_ = 0;   // tenths of a dB: LEVEL and TRIM together at which the take is as loud as it was heard
    uint8_t swing_ = 0;
    fx::lane::Record tuned_ = {core::kNoUnit, {}};   // the VOICE TUNE the singer heard, which a take of the line gets
};

}   // namespace app

#endif
