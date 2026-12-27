#ifndef __ENGINES_MODAL_H
#define __ENGINES_MODAL_H

// The Modal engine (design §2 "Body" family, audit 02 §2 item 7): the shared exciter (engines/Exciter.h) strikes a body of up to twelve
// resonant modes at a material's ratios (a membrane, a tabla's near-harmonic head, a free bar, a tuned marimba bar, a church bell). Each mode
// is a coupled-form two-pole resonator whose coefficients are set at the hit, never per block (a smooth route over structure would triple the
// cost, design §4), so every listen point is sampled per hit. STRIKE POSITION weighs the modes, DAMP shortens the high modes against the low,
// and a short pitch BEND gives a tom its drop. One object per lane (kOneObject): a new hit strikes the body that is still ringing, as a real
// drum is struck again, so a re-strike needs no declick. Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace modal {

// Parameter indices. Append-only: a new parameter takes the next index, an index is never reused or moved (files store them).
enum Param : uint8_t {
    HARDNESS, NOISE, BURST, VEL_HARD,                                   // EXCITE: the shared exciter
    MATERIAL, TUNE, STRETCH, DECAY, DAMP, POSITION, BEND, BEND_TIME,    // BODY: the resonator
    BOUNCE, RISE, SCATTER, NOISE_TONE,                                  // EXCITE again
    kParams
};

enum Material : uint8_t { kMembrane, kTabla, kBar, kMarimba, kBell };   // the ratio tables (Modal.cpp)

// Units: TUNE in tenths of a MIDI semitone (690 = A4 440 Hz), the body's lowest mode (a bell's: its hum). STRETCH 0..1000: 500 is the
// material's own ratios, 0 puts every mode on TUNE, 1000 squares the ratios. DECAY: ms from the hit to -60 dB of the lowest mode. DAMP 0..1000:
// 0 rings every mode as long as the lowest, 1000 makes a mode's decay fall with the square of its frequency ratio. POSITION 0..1000: centre to
// edge. BEND: tenths of a semitone the pitch starts above (or, negative, below) TUNE; BEND TIME: ms for the bend to fall to 1/1000 of it.
// The exciter's four: engines/Exciter.h.

extern const EngineDesc kDesc;

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;

}  // namespace modal
}  // namespace engines

#endif
