#ifndef __APP_MODES_SOURCEMODE_H
#define __APP_MODES_SOURCEMODE_H

#include "app/Model.h"
#include "app/PhraseChords.h"
#include "app/modes/ModeController.h"

namespace app {

// SOURCE (F03 #309, design 11.3 and 15): where the selected lane's rhythm comes from. Knob 0 is SOURCE (STEPS, EUCLID, WORLD A, WORLD B,
// FOLLOW, PHRASE); knobs 1-4 are that source's own: a phrase's KIND, PHRASE (the scroll), ROTATE and RATE; HITS, ROTATE, FILL and RATE for steps and Euclid; a
// world's COMBINE, CHANNEL (which world it is, WORLD chooses) and RANGE; FOLLOW's lane. SHIFT + PHRASE or KIND lands the phrase now (the next step line). The bottom row ends LENGTH, LILT (app/Accent.h: which of the lane's hits are lifted, every third step or the beats, and how far; PITCH is on NOTES), LEAN (how far off its lines the whole lane sounds). STRAY and FILL (what the
// lane does while FILL lifts it) sit in the places a source leaves free; a world lane has REACH where LENGTH is. Scrolling copies the bank's phrase (factory,
// then the card's) into the project (keepPhrase), and the lane takes it on the next bar line (the sequencer, F02). The screen draws the phrase as a pixel
// roll with the phrases either side (gfx/pages/Source.cpp). 
// Nine dots + three bars keeps a lane's own steps as a phrase of the project (MINE 1 to 8), after the bank's on the PHRASE knob.
// Face two, NOTES, has the same eight places for every source: PITCH, BASE, RANGE, STRAY, then REACH, FILL, ROOT, LENGTH. Face one keeps those its
// source has room for.
class SourceMode final : public ModeController {
   public:
    enum Tag : int16_t { Src = B::Mode, Kind, Pick, Rotate, Rate, EuRotate, Combine, Target, Pitch, Base, Channel, Range, Stray, Reach, OnFill, Lean, Lilt };

    enum Face : uint8_t { SOURCE, NOTES };

    explicit SourceMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == Rotate || b.id == EuRotate || b.id == Pick; }
    bool key(Key k) override;   // three bars: the chords of the phrase's file become the Ground's progression; with nine dots: the lane's own steps are kept as a phrase

    const PhraseChords* chords() const;   // what three bars takes; null: the lane's phrase has none

    // SOURCE's six places: the lane's source with the world slot folded in (WORLD A, WORLD B)
    static int sourcePlace(const LaneHead& h);
    static const char* sourceName(int place);
    // FILL accents and rolls the hits a lane reads from steps or a phrase: a world's own answer Energy by rank, a follower's are its leader's
    static bool hasFill(const LaneHead& h) { return h.source != SRC_FOLLOW && (h.source != SRC_WORLD || h.combine == COMB_BOTH); }
    // The phrase `dir` steps from the lane's on the shelf (PhraseShelf: the bank, then the project's own; -1, +1, round the end; 0: the lane's own), of `kind` (Role; NONE:
    // any): its place on the shelf, or -1. The screen's neighbours are the same walk.
    int bankNeighbour(int dir, uint8_t kind) const;

    int face() const { return face_; }
    void setFace(int f);

   private:
    void keepSteps();           // the lane's own steps as a phrase of this project
    void take(int bankIndex);   // the lane plays the bank's phrase `bankIndex` (kept in the project), from the next bar line
    Panel& p_;
    uint8_t face_ = SOURCE;
};

}  // namespace app

#endif
