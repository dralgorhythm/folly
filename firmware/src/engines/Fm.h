#ifndef __ENGINES_FM_H
#define __ENGINES_FM_H

// The FM engine (design §2 "Synth" family, audit 02 §2 item 2): two sine operators, a modulator with self-feedback phase-modulating a carrier,
// the modulator's depth (INDEX) under its own decay, phase reset at every note. No oversampling: the index is held under each pair's band
// limit (Carson's rule against Nyquist), so a high note thins instead of aliasing. The one-voice chord: CHORD runs up to four carrier and
// modulator pairs inside one voice, at the chord's intervals, so a chord costs one voice of the pool, not four. Bass, bells, keys, plucks,
// stabs. SUSTAIN 0 is a one-shot (the note rings its DECAY whatever its gate); above 0 the note holds until release(). Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace fm {

// Parameter indices. Append-only: a new parameter takes the next index, an index is never reused or moved (files store them).
enum Param : uint8_t {
    RATIO, FINE, INDEX, IDX_DECAY, FEEDBACK, VEL_IDX,      // EXCITE: the modulator
    TUNE, ATTACK, DECAY, SUSTAIN, RELEASE, CHORD,          // BODY: the carrier, its envelope, the chord
    IDX_HOLD, KEY_IDX,                                     // EXCITE
    BEND, BEND_TIME,                                       // BODY
    kParams
};

// Units: TUNE in tenths of a MIDI semitone (690 = A4 440 Hz), the carrier of the chord's root. RATIO picks the modulator : carrier ratio from
// kRatios (Fm.cpp); FINE detunes the modulator in tenths of a semitone. INDEX, FEEDBACK, VEL IDX, SUSTAIN 0..1000. IDX DECAY: ms for the
// index to fall 60 dB. ATTACK: ms, linear. DECAY: ms from the attack's top to -60 dB (or to SUSTAIN). RELEASE: ms to -60 dB after release().
// IDX HOLD: how much of the index stays when IDX DECAY has run. KEY IDX: the index falls for a note over middle C, to a half an octave at 1000. BEND:
// tenths of a semitone the note starts off its pitch; BEND TIME: ms until that has fallen 60 dB.
enum Chord : uint8_t { kOff, kOct, kFifth, kSus4, kMajor, kMinor, kMaj7, kMin7, kDom7, kStack,
                       kDim, kHalfDim, kSus2, kAug, kChordTypes };   // from kDim on: only a step's own chord asks for them (chordWithin), CHORD's knob stops at STACK
constexpr int kMaxNotes = 4;          // pairs in one voice (the largest chord)
constexpr float kDeclickMs = 1.5f;    // a re-strike fades the old voice's last value out over this (kernel bounds: 1 to 2 ms)

extern const EngineDesc kDesc;

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;
// The chord's intervals in semitones (n of them, the root first), for the tests.
const int8_t* chordNotes(int chord, int* n);
// The chord a voice plays for a step's own chord, given as its pitch classes over the root (bit k: k semitones up): the fullest one of three notes or
// more that has no note outside them, so it is never out of the step's key; a ninth plays as its seventh chord (kMaxNotes). kOff: there is none.
// The row's (ChordKnob::forStep): STACK is fifths and octaves, so it stays on a chord with a fifth.
int16_t chordForStep(int now, uint32_t classes);
float ratioOf(int ratio);

}  // namespace fm
}  // namespace engines

#endif
