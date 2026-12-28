#ifndef __APP_MODES_STEPMODE_H
#define __APP_MODES_STEPMODE_H

#include "app/Model.h"
#include "app/modes/SourceMode.h"

namespace app {

constexpr uint32_t kHoldMs = 350;

// STEPS (when the lane plays) and NOTES (which notes). The knobs are the whole lane's (SourceMode), or one step's while
// it is held or picked, until the page's key, a tap or an arrow lets it go (stepKnobs). ROOT, LENGTH, HITS and the
// sample knobs' FOLDER stay in Ui's switches. Keys: StepHouse.cpp.
class StepMode final : public ModeController {
   public:
    // past the lane's, which share the page
    enum Tag : int16_t { StepSlice = SourceMode::kTagsEnd, StepNudge, StepRatchet, StepWindow, StepPlays, StepSlide };

    StepMode(Panel& p, SourceMode& lane) : p_(p), laneKnobs_(lane) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override {
        return b.id == StepPlays || b.id == StepSlice || b.id == B::StepSample || laneKnobs_.clicks(b);
    }
    uint32_t visit(const Bind& b) const override { return laneKnobs_.visit(b); }
    void rest() override { laneKnobs_.rest(); }
    void keepSteps() { laneKnobs_.keepSteps(); }
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;

    int sub() const;   // 0 STEPS, 1 NOTES
    bool stepKnobs() const;   // held past a tap, or still picked
    bool picked() const { return picked_; }
    void pick(int idx);
    void unpick();
    // from settle(): drops what is held, and an open lock, once their place is gone
    void fix();
    void touch(const Bind& bd);   // an edit on an empty step puts a note on it first

    // ---- the house (StepHouse.cpp)
    bool house() const;
    bool onMusic() const;
    bool isDown(int idx) const;
    static constexpr uint32_t kOpenMs = 150;   // a lane's room opens in this time
    uint32_t openedAt() const { return openedAt_; }
    bool anyDown() const;
    // the screen frames a step, not just the one that sounds: three bars, C and P work on it
    bool marked() const;
    bool holds(int i) const { return i < kHeldKeys && down_[i].on; }
    bool taps(int i) const { return !down_[i].used; }
    void usedDown();
    void press(int i);
    int lift(int i);
    void letGo();
    void keep();   // held only on its own lane, Ground and page
    void follow();
    void before(int enc);   // a step held for a knob is no tap
    bool mine();
    void starts();
    void stops();
    bool knobHome(const Bind& b);   // false: no default here
    template <class F>
    // the other steps held (in Ui.cpp, its one caller: Panel is complete there)
    void eachOther(F&& f);

   private:
    int slidePos() const;   // a pool position
    int slideMs() const;
    int notesAnOctave() const;
    void lengthen(int dir);

    static constexpr int kHeldKeys = 8;
    uint32_t openedAt_ = 0u - kOpenMs;   // when the picked lane last changed
    struct Down {
        bool on, used;
        uint8_t idx, lane, pat;
        bool house;   // pressed on STEPS or NOTES
        uint32_t at;
    };
    struct From {
        int page, cursor, lane, pat;
        uint32_t opened;
    };
    float soundsAt() const;   // in the lane's steps; -1: stopped
    int heard() const;
    void park();   // the page stays, the music goes on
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
    template <class F>
    void eachPicked(F&& f);
    Down down_[kHeldKeys] = {};
    From from_ = {};   // the page as PLAY was pressed
    int before_ = -1;   // on show before the bar turned
    int half_ = 0;   // the eight steps of a bar chosen by hand
    int lane_ = -1, pat_ = -1;
    int shown_ = -1;
    uint32_t shownAt_ = 0;
    bool away_ = false;   // a hand has stopped the page

    bool picked_ = false;

    Panel& p_;
    SourceMode& laneKnobs_;
};

}   // namespace app

#endif
