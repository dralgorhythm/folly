#ifndef __APP_MODES_SOURCEMODE_H
#define __APP_MODES_SOURCEMODE_H

#include "app/Model.h"
#include "app/PhraseChords.h"
#include "app/modes/ModeController.h"

namespace app {

// SOURCE (F03 #309, design 11.3 and 15): where the selected lane's rhythm comes from. Knob 0 is SOURCE (STEPS, EUCLID, WORLD A, WORLD B,
// FOLLOW, PHRASE); knobs 1-4 are that source's own: a phrase's KIND, PHRASE (the scroll), ROTATE and RATE; Euclid's HITS and ROTATE; a
// world's COMBINE and CHANNEL (which world it is, WORLD chooses); FOLLOW's lane. SHIFT + PHRASE or KIND lands the phrase now (the next step line). The bottom row ends LENGTH, PITCH, BASE for every source. Scrolling copies the bank's phrase (factory,
// then the card's) into the project (keepPhrase), and the lane takes it on the next bar line (the sequencer, F02). The screen draws the phrase as a pixel
// roll with the phrases either side (gfx/pages/Source.cpp). One face.
class SourceMode final : public ModeController {
   public:
    enum Tag : int16_t { Src = B::Mode, Kind, Pick, Rotate, Rate, EuRotate, Combine, Target, Pitch, Base, Channel };

    explicit SourceMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;   // three bars: the chords of the phrase's file become the Ground's progression

    const PhraseChords* chords() const;   // what three bars takes; null: the lane's phrase has none

    // SOURCE's six places: the lane's source with the world slot folded in (WORLD A, WORLD B)
    static int sourcePlace(const LaneHead& h);
    static const char* sourceName(int place);
    // The phrase `dir` steps from the lane's in the bank (Panel::phrases; -1, +1, round the end; 0: the lane's own), of `kind` (Role; NONE:
    // any): its place in the bank, or -1. The screen's neighbours are the same walk.
    int bankNeighbour(int dir, uint8_t kind) const;

   private:
    void take(int bankIndex);   // the lane plays the bank's phrase `bankIndex` (kept in the project), from the next bar line
    Panel& p_;
};

}  // namespace app

#endif
