#ifndef __APP_LANENOTES_H
#define __APP_LANENOTES_H

#include "app/Model.h"
#include "app/Spelling.h"
#include "app/Theory.h"

namespace app {

// Where the lane's pass on show stands in the Ground's progression: a lane that follows the chord may play the same step as another note a bar later
struct ChordPlace {
    int first = 0;             // the pass's first step, in steps of the song from where the progression began
    int bar = 0, degree = -1;  // the chord heard: its bar, and what it is (WANDER, or a hand, may have changed it). -1: stopped, the progression as it is written
    uint8_t flags = 0;         // ChordFlag
    int now = 0;               // the step that sounds, counted as `first` is
};

// The notes a synth lane's step plays, read ahead of the sound: a stored note through the lane's lens (app/Lens.h), as Sequencer::play reads it,
// from the progression as it is written (and the chord heard, for its bars). tests/play/test_harmony.cpp holds the two together. Asked step after
// step, as they play: a CHORD lane's voicing is led from its last one.
class LaneNotes {
   public:
    LaneNotes(const Project& pj, const Ground& g, const LaneHead& ln, const ChordPlace& place) : pj_(pj), g_(g), ln_(ln), place_(place) {}
    // `l`: the lane's lens (app/Spelling.h laneLens), with the home the note is read from. `songStep`: the step of the song it plays on, from where
    // the progression began
    int at(const lens::Lane& l, int songStep, lens::Spelt sp, int chord, int inv, int spread, int* out);

   private:
    static constexpr int kNoBar = INT32_MIN;
    void chordOf(int step);
    int bassOf(int slot, int scale) const;
    const Project& pj_;
    const Ground& g_;
    const LaneHead& ln_;
    const ChordPlace& place_;
    int bar_ = kNoBar, start_ = kNoBar, root_ = 0, iv_[kMaxChordNotes] = {};   // the chord of the step asked for, since its change `start_`
    int n_ = 0, tri_ = kTriad, inv_ = 0, spread_ = 0, oct_ = 0, bass_ = 0;       // what its slot has of its own (Harmony.h HeardChord)
    uint8_t tag_ = 0;                                                            // ... and what a note written over it is marked with
    int led_[kMaxChordNotes] = {}, nLed_ = 0, ledBar_ = kNoBar, ledStart_ = kNoBar, ledNotch_ = 0;
};

// A single note's pitch through a lane's lens (lens::pitch on a synth lane), for the pages: the one copy of that reading outside the step player
int lensPitch(const lens::Lane& l, lens::Spelt sp, int root, int key, const lens::Chord* c);

// Where a picture puts a step's notes, MIDI, lowest first (a synth lane): the ones it plays. On a lane that reads the chords (FOLLOWS CHORD, TO
// CHORD), the ones it plays in the Ground's first chord, whichever sounds: the line keeps its shape and stands still while the chords move under it.
int drawnNotes(const Project& pj, const Ground& g, int lane, const LaneNote& note, int chord, int inv, int spread, int* out);

}  // namespace app

#endif
