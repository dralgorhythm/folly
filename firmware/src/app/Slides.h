#ifndef __APP_SLIDES_H
#define __APP_SLIDES_H

#include "app/Model.h"
#include "app/Theory.h"

namespace app {
struct SampleLib;

// SLIDE as a picture shows it: which of a lane's own steps glide, read ahead of the sound. The rule is Instrument::slideNote's, on the lane's steps as they
// repeat; tests/audio/test_slide.cpp plays random lines through both. What cannot be read ahead is a voice that has died away under its note: the
// instrument strikes there (EngineLanes::kSlideLevel).
struct NoteSlide {
    bool on = false;           // it is not struck: the note before goes on into it
    float from = 0.0f;         // ... from this pitch as it is drawn (drawnPitch), a MIDI note and its parts (a glide cut short starts where it had come to)
    int until = -1;            // the voice goes on into a later note this far from its own start, in 1/kSlideUnits steps; -1: it ends by its GATE
};
constexpr int kSlideUnits = cap::kTicksPerStep * kGatePerStep;   // a step: every NUDGE and every GATE is a whole number of these

// SLIDE on step i, ms: its lock, or the lane's value
int slideOn(const Ground& g, const Project& pj, int lane, int i);
// How long a step of the lane is, its RATE and all
float stepMs(const Project& pj, const Ground& g, int lane);
// Whether anything on the lane can glide: its engine bends, and the lane's value or a step's lock says how long
bool laneSlides(const Project& pj, const Ground& g, int lane);
// Where the lane's pass on show stands in the Ground's progression: a lane that follows the chord may play the same step as another note a bar later
struct ChordPlace {
    int first = 0;             // the pass's first step, in steps of the song from where the progression began
    int bar = 0, degree = -1;  // the chord heard: its bar, and what it is (WANDER, or a hand, may have changed it). -1: stopped, the progression as it is written
    uint8_t flags = 0;         // ChordFlag
};
// Steps [first, first + n)'s notes, lowest first as chordNotes gives them. `energy`: the level it plays at; a step under 100 % is taken to play.
void slidesOf(const Project& pj, const Ground& g, const SampleLib& lib, int lane, const ChordPlace& chords, bool fill, int energy, int first, int n, NoteSlide out[][kMaxChordNotes]);
// How much of the way is behind it at `part`, 0..1, of its time: even but for its two ends (EngineLanes::slideOn plays the same)
inline float slidePart(float part) { return part <= 0.0f ? 0.0f : part >= 1.0f ? 1.0f : part * part * (3.0f - 2.0f * part); }

}  // namespace app

#endif
