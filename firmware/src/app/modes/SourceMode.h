#ifndef __APP_MODES_SOURCEMODE_H
#define __APP_MODES_SOURCEMODE_H

#include "app/Model.h"
#include "app/PhraseChords.h"
#include "app/Picker.h"
#include "app/modes/ModeController.h"

namespace app {

// The knobs of the lane in hand on STEPS and NOTES (StepMode has the page and hands them here while they are no step's), one set a mode.
// STEPS is when it plays. PATTERN (F03 #309): its own steps, EUCLID, a phrase or another lane, which a World may play over (WORLD puts it there:
// app/modes/WorldMode.h). Then what that pattern has (HITS, ROTATE and FILL; a phrase's KIND, PHRASE and FILL, with ROTATE on FILL's knob while
// nine dots is held; the lane followed), and under the screen RATE, LENGTH, LILT (app/Accent.h) and LEAN.
// NOTES is which notes: PITCH, ROOT, BASE and STRAY, and the lane's arpeggio.
// Scrolling copies the bank's phrase (factory, then the card's) into the project (keepPhrase), and the lane takes it on the next bar line (the
// sequencer, F02); the knob key + PHRASE or KIND lands it now (the next step line). Nine dots + three bars keeps a lane's own steps as a phrase of
// the project (MINE 1 to 8), after the bank's on the PHRASE knob.
class SourceMode final : public ModeController {
   public:
    enum Tag : int16_t { Src = B::Mode, Kind, Pick, Rotate, Rate, EuRotate, Target, Pitch, Base, Stray, OnFill, Lean, Lilt, kTagsEnd };

    explicit SourceMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == Rotate || b.id == EuRotate || b.id == Pick; }
    // PATTERN, KIND and PHRASE turned one after the other are one choice: one step of UNDO, and a source passed on the way never plays the lane
    uint32_t visit(const Bind& b) const override { return b.id == Src || b.id == Kind || b.id == Pick ? pick_.visit() : 0; }
    void rest() override;
    void otherSong() { pick_.end(); waits_ = 0; }   // the song in memory is another: a click still in the air was for the old one's lane, and so was the wait
    void before(int enc);   // a knob of this page is about to turn
    void settle();   // each pass, before every input: PATTERN lands once the hand rests, and a choice ends where its lane, Ground or page is left
    // The lane has taken a phrase that the song has not reached yet (it starts on the bar line): what it plays is still what was there
    bool waitsForBar(int lane) const { return waits_ >> lane & 1; }
    bool key(Key k) override;   // three bars: the chords of the phrase's file become the Ground's progression; with nine dots: the lane's own steps are kept as a phrase

    const PhraseChords* chords() const;   // what three bars takes; null: the lane's phrase has none

    // PATTERN's places
    static int sourcePlace(const LaneHead& h);
    static const char* sourceName(int place);
    // FILL accents and rolls the hits a lane reads from steps or a phrase: a world's own answer Energy by rank, a follower's are its leader's
    static bool hasFill(const LaneHead& h) { return h.under != SRC_FOLLOW; }
    // The phrase `dir` steps from the lane's on the shelf (PhraseShelf: the bank, then the project's own; -1, +1, round the end; 0: the lane's own), of `kind` (Role; NONE:
    // any): its place on the shelf, or -1. The screen's neighbours are the same walk.
    int bankNeighbour(int dir, uint8_t kind) const;

    void keepSteps();           // the lane's own steps as a phrase of this project

   private:
    void take(int bankIndex);   // the lane plays the bank's phrase `bankIndex` (kept in the project), from the next bar line
    void open();                // a choice begins, from the lane as it is
    bool turned(const Bind& b, int d);   // apply's own work
    void landOn(int place);     // the lane's source becomes `place`, new to it in this choice
    void waitFor(int lane);     // lane's phrase starts on the next bar line
    int shown(const LaneHead& h) const { return pick_.on() ? pick_.at(sourcePlace(h)) : sourcePlace(h); }   // where the knob is: ahead of the lane until it lands
    static constexpr int kMostPlaces = 3;   // PATTERN's places after the first (the cpp's own list checks it)
    Panel& p_;
    Picker<LaneHead, kMostPlaces> pick_;   // each source the choice has been through, as the lane was on it: going back gives all of it back, its length too
    int8_t pickLane_ = -1, pickGround_ = -1;   // whose choice it is
    LaneHead last_{};           // that lane as the choice last left it: any other is somebody else's writing, and the choice is over
    uint16_t waits_ = 0;        // a bit for each lane whose phrase waits for the bar (they all start on the same line)
    int16_t waitStep_ = 0;      // the playhead as last seen since it was taken
};

}  // namespace app

#endif
