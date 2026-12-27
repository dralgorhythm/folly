#ifndef __ENGINES_PRISM_H
#define __ENGINES_PRISM_H

// PRISM, the macro oscillator: a MODEL and three macros, a sub and noise, then a per-voice filter with its own decaying envelope and an ADSR on the level. Written
// natively from public techniques: polyBLEP with one sample of look-ahead, Simper's TPT state-variable filter, Zavalishin's zero-delay ladder,
// integrated-wavetable differencing; Plaits (MIT) was read for reference only. Chords come from the host as notes, one voice each. Mono; COLOUR pans.
//
// The first models' macros:
//   VA        SHAPE triangle -> saw -> square -> narrow pulse   TIMBRE a second oscillator, detuned   MORPH hard sync (slave up to 2 octaves)
//   PWM       SHAPE pulse width 50% -> 8%                       TIMBRE its own PWM LFO's rate         MORPH ensemble (three pulses, spread)
//   SUPERSAW  SHAPE detune spread                               TIMBRE saws 1 -> 7                    MORPH centre -> sides
//   WAVETABLE SHAPE bank (GLASS, VOX, ORGAN, DIGI)              TIMBRE position through the bank      MORPH scan wobble
#include "engines/Engine.h"

namespace engines {
namespace prism {

// Append only, an index never reused: files store them.
enum Param : uint8_t {
    MODEL, SHAPE, TIMBRE, MORPH, SUB, NOISE, TUNE, VEL_TIMB,                 // EXCITE: the oscillator
    CUTOFF, RESO, FTYPE, FENV, FDECAY, KEYTRK, DRIVE, VEL_CUT,               // BODY face 1: the filter
    ATTACK, DECAY, SUSTAIN, RELEASE,                                         // BODY face 2: the amplitude envelope
    LFO_RATE, LFO_DEPTH, LFO_DEST, LFO_SHAPE,                                // has no effect; read only to turn old data into movers
    O2_LEVEL, O2_SHAPE, O2_TUNE, SUB_OCT, LOW_CUT,                           // EXCITE face 2: VA's second oscillator, the sub's octave, a low cut
    ATK_CURVE, LFO_FREE, BITS, RATE, GRIT_MIX,                               // the attack's curve, LFO (no effect), the converter (GRIT)
    CLIP,                                                                    // output drive, after the envelope
    BANK,                                                                    // WAVETABLE's card bank, 0..199; -1: built-in
    HI_CUT,                                                                  // the oscillators' band limit, Hz; 0: off
    GATE,                                                                    // at SUSTAIN 0: RING (the gate ignored) or GATE (released at gate-off)
    STACK,                                                                   // SUPERSAW as a unison of N (2..4) of VA's wave; 0: PRISM's spread
    GAIN,                                                                    // output make-up, 0.1 dB (0..+12 dB)
    O2_FINE,                                                                 // cents (-50..50), on top of O2 TUNE
    O2_BANK,                                                                 // beside a model other than VA, OSC 2 reads this card bank (-1: VA's wave), O2 SHAPE its frame
    OSC_LEVEL,                                                               // before the sub and noise, 0.1 dB (-600: off, noise only)
    RING,                                                                    // OSC 2 rings the first oscillator: the product's share, 0..1000
    SUB_TUNE,                                                                // past SUB OCT, tenths of a semitone
    ENV_TIMB,                                                                // the filter envelope onto TIMBRE, -1000..1000
    FINE,                                                                    // past TUNE's tenths, cents (-50..50)
    F2_TYPE, F2_CUT, F2_RESO, F2_ROUTE, F2_BAL, F2_ENV, F2_KEYT,             // FILTER 2, an SVF in series or beside the first; its cutoff follows filter 1's
    COMPAND, DRIFT, LOOP_ERR, WOW,                                           // GRIT's character (engines/PrismGrit.h), 0..1000, under GRIT MIX
    STACK_DET, STACK_MIX,                                                    // WAVETABLE's STACK: its detune (100 cents across the stack) and side level
    SUB_INV,                                                                 // the sub's polarity (0/1): PRISM's saw falls
    kParams
};

// Units: 0..1000 where nothing is said. TUNE: tenths of a MIDI semitone (600 = C4, what note 60 plays). CUTOFF: 20 Hz .. 20 kHz, log. FENV -1000..1000: -7..+7
// octaves. FDECAY, ATTACK, DECAY, RELEASE: ms (all but ATTACK to -60 dB). LFO RATE: 0.01 Hz (5..2000); no LFO value changes a sound (app/FactoryKits.h
// vibratoMoves reads two).
// O2 LEVEL -1000..1000 (under 0: inverted): on VA the second oscillator (0: TIMBRE's detuned twin; TIMBRE still detunes the pair), beside another model a VA
// oscillator added. O2 SHAPE: VA's SHAPE; under 0 the triangle fades to a sine at -1000. O2 TUNE: tenths of a semitone, +-24 semitones.
// SUB OCT -1..2: octaves under the oscillator, less one (0: one under). LOW CUT: Hz, a 12 dB/octave high-pass on the oscillators and the sub, before GRIT and the filter (0: off, the DC blocker).
// ATK CURVE: LINE or RC (a charge toward 1.3: fast, then slow). BITS 1..16 and RATE (hundreds of Hz, 10..441): a converter before the filter, off at BITS 0 or 16
// and RATE 0 or 441; GRIT MIX its wet share.
enum Model : uint8_t { kVa, kPwm, kSupersaw, kWavetable, kFold, kChip, kAdditive, kFormant, kPd, kModelCount };   // append only
enum FilterType : uint8_t { kLp, kBp, kHp, kLadder, kAcid, kClassic, kFilterTypes };   // append only: presets store it
enum LfoDest : uint8_t { kToPitch, kToTimbre, kToCutoff, kToMorph, kToLevel, kLfoDests };   // append only
enum LfoShape : uint8_t { kSine, kTri, kSaw, kHold, kSquare, kLfoShapes };

constexpr int kSaws = 7;
constexpr int kEnsemble = 3;
constexpr float kDeclickMs = 1.5f;     // a stolen voice fades out over this (kernel bounds: 1 to 2 ms)

extern const EngineDesc kDesc;

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;

// For the row (engines/Engine.h). With STACK, SUPERSAW's macros do other jobs and take other names.
const char* needs(const int16_t* v, int p);
const char* nameNow(const int16_t* v, int p);

}  // namespace prism
}  // namespace engines

#endif
