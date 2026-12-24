#ifndef __APP_MODES_STEPMODE_H
#define __APP_MODES_STEPMODE_H

#include "app/Model.h"
#include "app/modes/ModeController.h"

namespace app {

// STEP: the lane's steps, three faces the arrows move (Ui::stepFace). STEPS: the picked step, all eight knobs (nudge, ratchet, Energy window, when it plays, then note, velocity, gate, probability);
// 2/3 chord and arp, or on a sampler lane the sample per step; 3/3 the tracker. The view is its view-state.
//
// The tracker (StepTracker.cpp, docs/TRACKER.md) is STEP's third view: the same steps as rows, so nothing in it is new data. Its state (the cursor's row, the popover,
// OK held, IN SCALE, the last note on each lane) is this controller's. Ui calls into it at the few places a key or a knob behaves differently there: settle() (fix),
// keyUp (okUp), keyDown and turn (noTap), CLEAR (clear), a layer key (layerDown), a knob about to edit (touch).
// ROOT (LANE SMP) and the sample knobs' FOLDER stay in Ui's switches.
class StepMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { StepSlice = B::Mode, TrNote, TrOctave, TrInScale, StepNudge, StepRatchet, StepWindow, StepPlays, StepSlide };

    explicit StepMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == StepPlays || b.id == StepSlice || b.id == B::StepSample; }
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;
    void setFace(int f);   // 0 STEPS, 1 TRACKER, 2 CHORD (or SAMPLES)

    int sub() const { return sub_; }   // 0 note data; 1 chord and arp (a sampler lane: the sample per step); 2 the tracker

    // ---- the tracker
    int row() const { return row_; }                  // the cursor's row. Its step is PanelState::cursor: a lane shorter than the row repeats
    bool popover() const { return pop_; }             // (Ui::popover adds that the tracker is on screen)
    int stop() const { return stop_; }                // the last move would have left +-24 semitones: +1 above, -1 below, else 0
    bool scale() const { return scale_; }             // IN SCALE as asked for (Ui::inScale adds that the project has a scale and the lane is not a sampler's)
    int note() const;                                 // the cursor's note, or the one an empty step would get
    void sample(Text& name, Text& folder, bool& pending) const;   // a sampler lane's popover: the sample of the cursor's step
    void fix();                                       // from settle(): the cursor's step is the row's, a popover goes when its cell does
    void okUp();                                      // OK came up: a tap acts
    void noTap() { if (okDown_) okUsed_ = true; }     // anything done while OK is down makes it no tap
    void clear();                                     // CLEAR on the tracker: the step goes
    void layerDown(int i);                            // a layer key is a lane here
    void touch(const Bind& bd);                                 // a knob is about to turn: one that edits the cursor's step puts a note on it first

   private:
    int slidePos() const;    // SLIDE: the step under the finger, or the open lock's, as a pool position; -1: the lane's own value
    int slideMs() const;
    bool trackerOn() const;                           // this mode is on its tracker view (what Ui::tracker answers for the panel)
    bool follows() const;                              // the lane's notes follow the key or the chords (Ui::noteLane)
    int notesAnOctave() const;
    bool inScaleNow() const;                           // IN SCALE as it bites: asked for, a scale set, and not a sampler lane (Ui::inScale)
    void enter();                                     // STEP pressed into the view: the row of the step the editor was on
    void lengthen(int dir);
    bool trackerKey(Key k);                           // false: the key does what it does elsewhere
    void move(int d, bool octave);
    void open();
    void close();
    void snap(const char* label, bool fresh);
    StepCore& begin();

    Panel& p_;
    int sub_ = 0;
    int row_ = 0, popRow_ = 0, popLane_ = 0, popPat_ = 0;   // the tracker's cursor row, and the cell the popover belongs to
    bool pop_ = false, okDown_ = false, okUsed_ = false;    // OK is a tap when it comes up with nothing done while it was down
    bool run_ = false;          // a run of edits under one undo: it ends when the popover closes
    bool scale_ = false;        // IN SCALE (not in the project: it is how you are working, not what the song is)
    int8_t stop_ = 0;
    int8_t last_[kLanes] = {};  // the last note entered on each lane (lanes have roots of their own)
};

}  // namespace app

#endif
