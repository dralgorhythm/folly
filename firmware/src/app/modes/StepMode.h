#ifndef __APP_MODES_STEPMODE_H
#define __APP_MODES_STEPMODE_H

#include "app/Model.h"
#include "app/modes/SourceMode.h"

namespace app {

constexpr uint32_t kHoldMs = 350;   // longer is held, not tapped

// STEPS (when the lane plays) and NOTES (which notes). The knobs are the whole lane's (SourceMode); of one step while it is held, and after, until the page's
// key, a tap or an arrow lets it go (stepKnobs). ROOT, LENGTH, HITS and the sample knobs' FOLDER stay in Ui's switches. Keys: StepHouse.cpp.
class StepMode final : public ModeController {
   public:
    // past the lane's, which share the page
    enum Tag : int16_t { StepSlice = SourceMode::kTagsEnd, StepNudge, StepRatchet, StepWindow, StepPlays, StepSlide };

    StepMode(Panel& p, SourceMode& lane) : p_(p), laneKnobs_(lane) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == StepPlays || b.id == StepSlice || b.id == B::StepSample || laneKnobs_.clicks(b); }
    uint32_t visit(const Bind& b) const override { return laneKnobs_.visit(b); }
    void rest() override { laneKnobs_.rest(); }
    void keepSteps() { laneKnobs_.keepSteps(); }
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;

    int sub() const;                                  // 0 STEPS, 1 NOTES
    bool stepKnobs() const;                           // held down past a tap, or still picked
    bool picked() const { return picked_; }
    void pick(int idx);
    void unpick();
    void fix();                                       // from settle(): what is held, and an open lock, go when their place does
    void touch(const Bind& bd);                       // a knob that edits the framed step puts a note on it first

    // ---- the house (StepHouse.cpp)
    bool house() const;
    bool onMusic() const;
    bool isDown(int idx) const;
    static constexpr uint32_t kOpenMs = 150;          // a lane's room opens in so long
    uint32_t openedAt() const { return openedAt_; }
    bool anyDown() const;
    bool marked() const;   // the screen frames a step, and not the one that happens to sound: what three bars, C and P work on
    bool holds(int i) const { return i < kHeldKeys && down_[i].on; }
    bool taps(int i) const { return !down_[i].used; }                  // nothing has been done with it yet
    void usedDown();                                  // held for something: no tap
    void press(int i);
    int lift(int i);
    void letGo();
    void keep();                                      // what is held stays held only on its own lane, Ground and page
    void follow();                                    // once a tick
    void before(int enc) ;                             // a step held is no tap
    bool mine();
    void starts();
    void stops();
    bool knobHome(const Bind& b);                     // false: no start here
    template <class F>
    void eachOther(F&& f);                            // the other steps held (Ui.cpp, its one caller: Panel is whole there)

   private:
    int slidePos() const;    // as a pool position
    int slideMs() const;
    int notesAnOctave() const;
    void lengthen(int dir);

    static constexpr int kHeldKeys = 8;
    uint32_t openedAt_ = 0u - kOpenMs;                // when the picked lane last changed
    struct Down { bool on, used; uint8_t idx, lane, pat; uint32_t at; };
    struct From { int page, cursor, lane, pat; uint32_t opened; };
    float soundsAt() const;                           // in the lane's steps; -1: stopped
    int heard() const;
    void park();                                      // the page stays, the music goes on
    bool caught();
    bool hit(int dir);
    bool along(int to);
    void octave(int dir);
    bool fourSlices(int dir);
    void longer(int dir);
    bool verb(Key k);
    bool houseKey(Key k);
    void put(int idx, bool on);
    void wipe(int idx);
    template <class F> void eachPicked(F&& f);
    Down down_[kHeldKeys] = {};
    From from_ = {};                                  // the page as PLAY was pressed
    int before_ = -1;                                 // on show before the bar turned
    int half_ = 0;                                    // which eight of a bar the hand chose
    int lane_ = -1, pat_ = -1;                        // when last looked at
    int shown_ = -1;
    uint32_t shownAt_ = 0;
    bool away_ = false;                               // a hand has stopped the page

    bool picked_ = false;                             // the cursor's step keeps the knobs

    Panel& p_;
    SourceMode& laneKnobs_;
};

}  // namespace app

#endif
