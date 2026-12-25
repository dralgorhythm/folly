// The song's scale as the lane effects build harmony from it (Resonator.cpp, Singer.cpp).
#pragma once
#include "app/Theory.h"
#include "fx/lane/LaneFx.h"

namespace fx {
namespace lane {
constexpr int kRootNote = 48;   // C, the octave under the middle one
constexpr int kSeven = 7;
// How many semitones over the key `step` steps of its scale are. No scale is set: MAJOR's, as its chords are. A scale of five or six has no step for every
// one of a chord's seven, so a step in the chord takes the next one up
constexpr int kMajor = 1;   // app/Theory.h kScales' row
inline int scaleRow(const Song& song) { return song.scale > 0 && song.scale < app::kScaleCount ? song.scale : kMajor; }
inline int stepsIn(int row) { return app::kScales[row].count; }
inline int semis(int row, int step) {
    const int n = stepsIn(row);
    int oct = 0;
    while (step < 0) { step += n; --oct; }
    while (step >= n) { step -= n; ++oct; }
    return 12 * oct + app::kScales[row].deg[step];
}
inline int chordStep(int row, int seventh) { return (seventh / kSeven) * stepsIn(row) + ((seventh % kSeven) * stepsIn(row) + kSeven - 1) / kSeven; }

}  // namespace lane
}  // namespace fx
