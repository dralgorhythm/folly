#ifndef __APP_SLIDES_H
#define __APP_SLIDES_H

#include "app/LaneNotes.h"
#include "app/Model.h"
#include "app/Theory.h"
#include "engines/ColourParams.h"

namespace app {
struct SampleLib;

// SLIDE as a picture shows it: which of a lane's own steps glide, read ahead by Instrument::slideNote's rule
// (tests/audio/test_slide.cpp holds the two alike). A voice that has died away under its note can't be foreseen: the
// instrument strikes there (EngineLanes::kSlideLevel).
struct NoteSlide {
    bool on = false;   // not struck: the note before goes on into it
    float from = 0.0f;   // the pitch it starts at, as drawn (drawnNotes): a MIDI note and its parts
    // the voice goes on into a later note this far from its own start, in 1/kSlideUnits steps; -1: it ends by its GATE
    int until = -1;
};
// a step: every NUDGE and GATE is a whole number of these
constexpr int kSlideUnits = cap::kTicksPerStep * kGatePerStep;

constexpr uint8_t kSlideKey = kLockColour + engines::colour::SLIDE;   // a step's own SLIDE among its locks
// step i's, ms: its lock, or the lane's value
int slideOn(const Ground& g, const Project& pj, int lane, int i);
float stepMs(const Project& pj, const Ground& g, int lane);
bool laneSlides(const Project& pj, const Ground& g, int lane);
// Steps [first, first + n)'s notes, lowest first. `energy`: the level playing; a step under 100 % counts as playing.
void slidesOf(const Project& pj, const Ground& g, const SampleLib& lib, int lane, const ChordPlace& chords, bool fill,
              int energy, int first, int n, NoteSlide out[][kMaxChordNotes]);
// The share of the way behind it at `part`, 0..1, of its time (EngineLanes::slideOn must play the same)
inline float slidePart(float part) {
    return part <= 0.0f ? 0.0f : part >= 1.0f ? 1.0f : part * part * (3.0f - 2.0f * part);
}

}   // namespace app

#endif
