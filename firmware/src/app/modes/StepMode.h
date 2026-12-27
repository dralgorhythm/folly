#ifndef __APP_MODES_STEPMODE_H
#define __APP_MODES_STEPMODE_H

#include "app/Model.h"
#include "app/modes/SourceMode.h"

namespace app {

constexpr uint32_t kHoldMs = 350;   // a step's key down so long is held, not tapped

// STEPS and NOTES: a room for each lane, a window for each step. STEPS is when the lane plays, NOTES which notes. The knobs are the whole lane's
// (SourceMode has them); of one step while it is held, and after, until the page's key, a tap or an arrow lets it go (stepKnobs): on STEPS nudge,
// ratchet, Energy window and when it plays, on NOTES its chord, or on a sampler lane its sample, and on both note, velocity, gate and probability.
// The view is its view-state; its keys are in StepHouse.cpp. ROOT (LANE SMP), LENGTH, HITS and the sample knobs' FOLDER stay in Ui's switches.
class StepMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start past the lane's, which share the page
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
    bool stepKnobs() const;                           // the knobs are one step's: held down past a tap, or still picked
    bool picked() const { return picked_; }           // ... picked: the cursor's
    void pick(int idx);
    void unpick();
    void fix();                                       // from settle(): what is held, and an open lock, go when their place does
    void touch(const Bind& bd);                       // a knob is about to turn: one that edits the framed step puts a note on it first

    // ---- the house (StepHouse.cpp): STEPS and NOTES under the hands
    bool house() const;                               // this mode is on it
    bool onMusic() const;                             // ... and goes with the song
    bool isDown(int idx) const;                       // the step's key is held
    static constexpr uint32_t kOpenMs = 150;          // a lane's room opens in so long
    uint32_t openedAt() const { return openedAt_; }
    bool anyDown() const;
    bool marked() const;   // the screen frames a step, and it is not the one that happens to sound: what three bars work on, alone or with C or P held
    bool holds(int i) const { return i < kHeldKeys && down_[i].on; }   // the lane key went down as a step
    bool taps(int i) const { return !down_[i].used; }                  // ... and nothing has been done with it yet
    void usedDown();                                  // what is held was held for something
    void press(int i);
    int lift(int i);
    void letGo();
    void keep();                                      // what is held stays held only on its own lane, Ground and page
    void follow();                                    // once a tick
    void before(int enc) ;                             // a knob is about to turn: a step held is no tap
    bool mine();
    void starts();                                    // PLAY
    void stops();                                     // STOP
    bool knobHome(const Bind& b);                     // false: this knob has no start here
    template <class F>
    void eachOther(F&& f);                            // the other steps held with the one the cursor is on (Ui.cpp, its one caller: Panel is whole there)

   private:
    int slidePos() const;    // SLIDE: the step it is of, as a pool position
    int slideMs() const;
    int notesAnOctave() const;
    void lengthen(int dir);

    static constexpr int kHeldKeys = 8;               // the lane keys that are steps
    uint32_t openedAt_ = 0u - kOpenMs;                // when the picked lane last became another
    struct Down { bool on, used; uint8_t idx, lane, pat; uint32_t at; };
    struct From { int page, cursor, lane, pat; uint32_t opened; };
    float soundsAt() const;                           // where the lane sounds, in its steps (-1: stopped)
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
    int before_ = -1;                                 // the eight steps on show before the bar turned
    int half_ = 0;                                    // which eight of a bar the hand chose
    int lane_ = -1, pat_ = -1;                        // what the page was on when last looked at
    int shown_ = -1;                                  // the song's step on show, and since when
    uint32_t shownAt_ = 0;
    bool away_ = false;                               // a hand has stopped the page

    bool picked_ = false;                             // the step under the cursor keeps the knobs

    Panel& p_;
    SourceMode& laneKnobs_;
};

}  // namespace app

#endif
