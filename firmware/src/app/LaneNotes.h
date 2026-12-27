#ifndef __APP_LANENOTES_H
#define __APP_LANENOTES_H

#include "app/Model.h"
#include "app/Spelling.h"
#include "app/Theory.h"

namespace app {

// Where the lane's pass on show stands in the progression: a step may play another note a bar later.
struct ChordPlace {
    int first = 0;             // in song steps from where the progression began
    int bar = 0, degree = -1;  // the chord heard (WANDER, or a hand, may have changed it). -1: stopped, the progression as written
    uint8_t flags = 0;         // ChordFlag
    int now = 0;               // counted as `first` is
};

// The notes a synth lane's step plays, read ahead as Sequencer::play reads them. Must be asked step after step, as they play: a CHORD lane's voicing is led from its last one.
class LaneNotes {
   public:
    LaneNotes(const Project& pj, const Ground& g, const LaneHead& ln, const ChordPlace& place) : pj_(pj), g_(g), ln_(ln), place_(place) {}
    // `l`: app/Spelling.h laneLens. `songStep`: from where the progression began.
    int at(const lens::Lane& l, int songStep, lens::Spelt sp, int chord, int inv, int spread, int* out);

   private:
    static constexpr int kNoBar = INT32_MIN;
    void chordOf(int step);
    int bassOf(int slot, int scale) const;
    const Project& pj_;
    const Ground& g_;
    const LaneHead& ln_;
    const ChordPlace& place_;
    int bar_ = kNoBar, start_ = kNoBar, root_ = 0, iv_[kMaxChordNotes] = {};   // since its change `start_`
    int n_ = 0, tri_ = kTriad, inv_ = 0, spread_ = 0, oct_ = 0, bass_ = 0;       // Harmony.h HeardChord
    uint8_t tag_ = 0;                                                            // what a note written over it is marked with
    int led_[kMaxChordNotes] = {}, nLed_ = 0, ledBar_ = kNoBar, ledStart_ = kNoBar, ledNotch_ = 0;
};

// MIDI, lowest first. A lane that reads the chords is drawn in the Ground's first chord, whichever sounds, so the line stands still.
int drawnNotes(const Project& pj, const Ground& g, int lane, const LaneNote& note, int chord, int inv, int spread, int* out);

}  // namespace app

#endif
