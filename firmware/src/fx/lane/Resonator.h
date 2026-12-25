// What RESONATOR's page asks of it beyond the registry's row (Resonator.cpp, gfx/pages/SlotPage.cpp).
#pragma once
#include "fx/lane/LaneFx.h"

namespace fx {
namespace lane {

constexpr int kStrings = 4;
void stringNotes(const int16_t* v, const Song& song, uint8_t* notes);   // the MIDI note each is tuned to: kStrings of them

// The song's scale as a chord is built from it (no scale: MAJOR's): semitones over the key at a step, and the step a seven-note scale's `seventh` is in one of five or six
int scaleRow(const Song& song);
int semis(int row, int step);
int chordStep(int row, int seventh);
constexpr int kRootNote = 48;   // C, the octave under the middle one

}  // namespace lane
}  // namespace fx
