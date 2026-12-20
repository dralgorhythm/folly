#ifndef __APP_MODES_PROJECTMODE_H
#define __APP_MODES_PROJECTMODE_H

#include "app/modes/ModeController.h"

namespace app {

// PROJECT: three views, INFO cycles them. 1/3 the key, scale, tempo, the card's slots and the clock; 2/3 the lanes' MIDI; 3/3 EXPORT. The view and the lane the MIDI
// view is on are its view-state. The slot on the card (Panel::slot_) is shared with the load, save and delete the rest of the panel does, so Ui keeps it.
// TEMPO and SWING (shared with PLAY) stay in Ui's switches.
class ProjectMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { ExportSong = B::Mode, ExportKindB, CardSlot, MidiLane, MidiShared, ClockSrc };
    static constexpr int kGlobClock = 4;   // CLOCK's place on the GLOBAL page (Params.cpp)

    explicit ProjectMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;
    void cycleView() override;

    int sub() const { return sub_; }           // 0 key, scale and card; 1 the lanes' MIDI; 2 export
    int midiLane() const { return midiLane_; }

   private:
    Panel& p_;
    int sub_ = 0, midiLane_ = 0;
};

}  // namespace app

#endif
