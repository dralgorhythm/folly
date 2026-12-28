#ifndef __ENGINES_FM_H
#define __ENGINES_FM_H

// The FM engine: a sine modulator with self-feedback phase-modulating a sine carrier, its depth (INDEX) under its own
// decay, phase reset at every note. No oversampling: the index is held under each pair's band limit (Carson's rule
// against Nyquist), so a high note thins instead of aliasing. CHORD runs up to four pairs inside one voice, so a chord
// costs one voice of the pool. SUSTAIN 0 is a one-shot (the gate is ignored). Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace fm {

// Append only, an index never reused: files store them.
enum Param : uint8_t {
    RATIO,
    FINE,
    INDEX,
    IDX_DECAY,
    FEEDBACK,
    VEL_IDX,   // the modulator
    TUNE,
    ATTACK,
    DECAY,
    SUSTAIN,
    RELEASE,
    CHORD,   // the carrier, its envelope, the chord
    IDX_HOLD,
    KEY_IDX,   // the modulator
    BEND,
    BEND_TIME,   // the carrier
    kParams
};

// Units: TUNE in tenths of a MIDI semitone (690 = A4 440 Hz), the chord's root. RATIO indexes kRatios (Fm.cpp),
// modulator : carrier; FINE detunes the modulator, tenths of a semitone. INDEX, FEEDBACK, VEL IDX, SUSTAIN 0..1000.
// ATTACK: ms, linear. IDX DECAY, DECAY (or to SUSTAIN), RELEASE, BEND TIME: ms to fall 60 dB. IDX HOLD: the index left
// when IDX DECAY has run. KEY IDX: the index falls for notes over middle C, to a half an octave at 1000. BEND: tenths
// of a semitone the note starts off its pitch.
enum Chord : uint8_t {
    kOff,
    kOct,
    kFifth,
    kSus4,
    kMajor,
    kMinor,
    kMaj7,
    kMin7,
    kDom7,
    kStack,
    // from kDim on: a step's own chord only (chordWithin); CHORD's knob stops at STACK
    kDim,
    kHalfDim,
    kSus2,
    kAug,
    kChordTypes
};
constexpr int kMaxNotes = 4;   // pairs in one voice
constexpr float kDeclickMs = 1.5f;   // a re-strike fades the old voice out over this (kernel bounds: 1 to 2 ms)

extern const EngineDesc kDesc;

struct Preset {
    const char* name;
    int16_t v[kParams];
};
extern const Preset kPresets[];
extern const int kPresetCount;
// The chord's n intervals in semitones, the root first, for the tests.
const int8_t* chordNotes(int chord, int* n);
// The chord a voice plays for a step's own chord, given as pitch classes over the root (bit k: k semitones up): the
// fullest one of three notes or more with no note outside them, so never out of the step's key; a ninth plays as its
// seventh chord. kOff: none. STACK stays on a chord with a fifth. (ChordKnob::forStep)
int16_t chordForStep(int now, uint32_t classes);
float ratioOf(int ratio);

}   // namespace fm
}   // namespace engines

#endif
