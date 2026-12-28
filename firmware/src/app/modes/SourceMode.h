#ifndef __APP_MODES_SOURCEMODE_H
#define __APP_MODES_SOURCEMODE_H

#include "app/Model.h"
#include "app/PhraseChords.h"
#include "app/Picker.h"
#include "app/modes/ModeController.h"

namespace app {

// The knobs of the lane in hand on STEPS (when it plays) and NOTES (which notes), while they are no step's; StepMode
// has the page and hands them here. Scrolling copies the bank's phrase into the project (keepPhrase); the lane takes it
// on the next bar line (the sequencer), or with the knob key held at the next step line. Nine dots + three bars keeps a
// lane's own steps as a phrase of the project, after the bank's on the PHRASE knob.
class SourceMode final : public ModeController {
   public:
    enum Tag : int16_t {
        Src = B::Mode,
        Kind,
        Pick,
        Rotate,
        Rate,
        EuRotate,
        Target,
        Pitch,
        Base,
        Stray,
        OnFill,
        Lean,
        Lilt,
        kTagsEnd
    };

    explicit SourceMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == Rotate || b.id == EuRotate || b.id == Pick; }
    // turned one after the other they are one UNDO, and a source passed on the way never plays the lane
    uint32_t visit(const Bind& b) const override {
        return b.id == Src || b.id == Kind || b.id == Pick ? pick_.visit() : 0;
    }
    void rest() override;
    void otherSong() {
        pick_.end();
        waits_ = 0;
    }   // a click still in the air was for the old song's lane
    void before(int enc);
    // each pass, before every input: PATTERN lands once the hand rests, and a choice ends where its lane, Ground or
    // page is left
    void settle();
    // Its phrase starts on the bar line: until then it plays what was there
    bool waitsForBar(int lane) const { return waits_ >> lane & 1; }
    bool key(Key k) override;   // three bars: the phrase's chords become the Ground's; with nine dots: keepSteps

    const PhraseChords* chords() const;   // null: the lane's phrase has none

    static int sourcePlace(const LaneHead& h);
    static const char* sourceName(int place);
    // A world's own hits answer Energy by rank, a follower's are its leader's
    static bool hasFill(const LaneHead& h) { return h.under != SRC_FOLLOW; }
    // The phrase `dir` steps from the lane's (-1, +1, round the end; 0: the lane's own), of `kind` (Role; NONE: any):
    // its place on the PhraseShelf, or -1.
    int bankNeighbour(int dir, uint8_t kind) const;
    void keepSteps();

   private:
    void take(int bankIndex);   // from the next bar line
    void open();
    bool turned(const Bind& b, int d);
    void landOn(int place);   // new to it in this choice
    void waitFor(int lane);   // its phrase starts on the next bar line
    // ahead of the lane until it lands
    int shown(const LaneHead& h) const { return pick_.on() ? pick_.at(sourcePlace(h)) : sourcePlace(h); }
    static constexpr int kMostPlaces = 3;   // the places after the first (the cpp's own list checks it)
    Panel& p_;
    // each source passed, as the lane was on it: going back gives all of it back, its length too
    Picker<LaneHead, kMostPlaces> pick_;
    int8_t pickLane_ = -1, pickGround_ = -1;   // whose choice it is
    // as the choice last left it: any other is somebody else's writing, and the choice is over
    LaneHead last_{};
    uint16_t waits_ = 0;   // a bit for each lane whose phrase waits for the bar
    int16_t waitStep_ = 0;   // the playhead as last seen since
};

}   // namespace app

#endif
