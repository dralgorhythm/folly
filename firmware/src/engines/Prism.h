#ifndef __ENGINES_PRISM_H
#define __ENGINES_PRISM_H

// PRISM, the macro oscillator (research/classic-engine-plan.md in the project files; issue #364): one oscillator core with a MODEL knob and
// three macros per model, SHAPE, TIMBRE and MORPH, each musical over its whole travel; a sub an octave down and noise; then a per-voice
// filter with its own decaying envelope and an ADSR amplitude envelope. Written natively from public techniques (polyBLEP steps applied as
// events with one sample of look-ahead, Simper's TPT state-variable filter, Zavalishin's zero-delay ladder, integrated-wavetable
// differencing); Plaits (MIT, vendored) was read for reference only. Polyphonic: chords come from the host as notes (kChords), one voice each.
// Mono; COLOUR pans. It replaces CATHODE after launch (N-C5).
//
// Models (slice one, N-C1):
//   VA        SHAPE triangle -> saw -> square -> narrow pulse   TIMBRE a second oscillator, detuned   MORPH hard sync (slave up to 2 octaves)
//   PWM       SHAPE pulse width 50% -> 8%                       TIMBRE its own PWM LFO's rate         MORPH ensemble (three pulses, spread)
//   SUPERSAW  SHAPE detune spread                               TIMBRE saws 1 -> 7                    MORPH centre -> sides
//   WAVETABLE SHAPE bank (GLASS, VOX, ORGAN, DIGI)              TIMBRE position through the bank      MORPH scan wobble
// N-C2 appends ADDITIVE, FOLD, FORMANT, CHIP and the MUTATE stage (new list entries and new parameters only: indices never move).
#include "engines/Engine.h"

namespace engines {
namespace prism {

// Parameter indices. Append-only: a new parameter takes the next index, an index is never reused or moved (files store them).
enum Param : uint8_t {
    MODEL, SHAPE, TIMBRE, MORPH, SUB, NOISE, TUNE, VEL_TIMB,                 // EXCITE: the oscillator
    CUTOFF, RESO, FTYPE, FENV, FDECAY, KEYTRK, DRIVE, VEL_CUT,               // BODY face 1: the filter
    ATTACK, DECAY, SUSTAIN, RELEASE,                                         // BODY face 2: the amplitude envelope
    LFO_RATE, LFO_DEPTH, LFO_DEST, LFO_SHAPE,                                // COLOUR face 2: the LFO (per voice, restarted at the note)
    O2_LEVEL, O2_SHAPE, O2_TUNE, SUB_OCT, LOW_CUT,                           // EXCITE face 2: VA's second oscillator, the sub's octave, a low cut
    ATK_CURVE, LFO_FREE, BITS, RATE, GRIT_MIX,                               // the attack's curve, a free-running LFO, the converter (GRIT)
    CLIP,                                                                    // the output drive after the envelope (CATHODE's GRIT CLIP)
    BANK,                                                                    // WAVETABLE's card bank: the catalogue index 0..199, -1 built-in
    HI_CUT,                                                                  // the oscillators' band limit (Hz; CATHODE's mips stop near sr/4), 0 off
    GATE,                                                                    // SUSTAIN 0: RING (a one-shot, the gate ignored) or GATE (CATHODE's: released at gate-off)
    STACK,                                                                   // SUPERSAW as CATHODE's unison: N (2..4) of VA's wave; 0 PRISM's spread
    GAIN,                                                                    // output make-up, tenths of a dB (0..+12 dB): past COLOUR LEVEL's +6
    O2_FINE,                                                                 // OSC 2's pitch in cents (-50..+50), on top of O2 TUNE's tenths of a semitone
    O2_BANK,                                                                 // OSC 2 beside a model other than VA reads this card bank (-1: VA's wave); O2 SHAPE its frame
    OSC_LEVEL,                                                               // the oscillators' level before the sub and noise, tenths of a dB (-600: off, CATHODE's noise-only)
    RING,                                                                    // OSC 2 rings the first oscillator: CATHODE's RING (0..1000, the product's share)
    SUB_TUNE,                                                                // the sub's pitch past SUB OCT, tenths of a semitone (a sub under the note, the oscillator a fifth up)
    ENV_TIMB,                                                                // the filter envelope onto TIMBRE (-1000..1000): CATHODE's ENV > PD and its wavetable position
    FINE,                                                                    // the voice's pitch past TUNE's tenths, in cents (-50..50): CATHODE's cent-exact oscillators
    F2_TYPE, F2_CUT, F2_RESO, F2_ROUTE, F2_BAL, F2_ENV, F2_KEYT,             // FILTER 2: CATHODE's second filter (an SVF), in series or beside the first; its cutoff follows filter 1's
    COMPAND, DRIFT, LOOP_ERR, WOW,                                           // CATHODE's GRIT character (engines/PrismGrit.h), 0..1000, under GRIT MIX
    STACK_DET, STACK_MIX,                                                    // WAVETABLE's STACK: CATHODE's unison detune (its 100 cents across the stack) and side level
    SUB_INV,                                                                 // the sub's polarity (0/1): CATHODE's saw rises where PRISM's falls, so its sub cancels where PRISM's adds
    kParams
};

// Units: SHAPE, TIMBRE, MORPH, SUB, NOISE, VEL TIMB, RESO, KEYTRK, DRIVE, VEL CUT, SUSTAIN, LFO DEPTH 0..1000. TUNE in tenths of a MIDI
// semitone (600 = C4, the pitch note 60 plays). CUTOFF 0..1000 = 20 Hz .. 20 kHz on a log scale. FENV -1000..1000 = -7..+7 octaves at the
// envelope's top. FDECAY, ATTACK, DECAY, RELEASE: ms (DECAY and RELEASE to -60 dB; the filter envelope falls 60 dB over FDECAY).
// LFO RATE: hundredths of a Hz (5 .. 2000 = 0.05 .. 20 Hz).
// O2 LEVEL 0..1000 (under 0: the same, inverted): a second oscillator of its own, with O2 SHAPE (VA's SHAPE travel; under 0 the triangle fades to a pure sine at -1000) and O2 TUNE (tenths of a semitone, -24 .. +24). On VA it
// is the second oscillator (0: TIMBRE's detuned twin, as before; TIMBRE still detunes the pair); beside any other model, a VA oscillator added. SUB OCT: octaves under the oscillator, -1 .. +2
// read as 0 .. -3 (0 = one octave under, the default). LOW CUT: Hz of a 12 dB/octave high-pass after the filter (0: off, the DC blocker).
// ATK CURVE: LINE (the default) or RC (an analog-style charge: fast, then slow, toward 1.3, as CATHODE's). LFO FREE: OFF (the LFO restarts
// with each note, the default) or ON (it runs on the lane's clock, as CATHODE's). BITS 1..16 and RATE (hundreds of Hz, 10..441) are a converter
// before the filter: sample-and-hold at RATE, then BITS of resolution; GRIT MIX 0..1000 its wet share. BITS 0 or 16 and RATE 0 or 441: off.
enum Model : uint8_t { kVa, kPwm, kSupersaw, kWavetable, kFold, kChip, kAdditive, kFormant, kPd, kModelCount };   // append only
enum FilterType : uint8_t { kLp, kBp, kHp, kLadder, kAcid, kClassic, kFilterTypes };   // append only: presets store the index
enum LfoDest : uint8_t { kToPitch, kToTimbre, kToCutoff, kToMorph, kToLevel, kLfoDests };   // append only
enum LfoShape : uint8_t { kSine, kTri, kSaw, kHold, kSquare, kLfoShapes };

constexpr int kSaws = 7;               // SUPERSAW's most saws
constexpr int kEnsemble = 3;           // PWM's pulses at full MORPH
constexpr float kDeclickMs = 1.5f;     // a voice taken while it sounds fades its last value out over this (kernel bounds: 1 to 2 ms)

extern const EngineDesc kDesc;

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;
const Preset* findPreset(const char* name);

// What knob p waits for before it does anything in the patch v (kParams values), ("SUB": the page says NEEDS SUB), or null when it works now: the knob is drawn dim and the page
// says why. nameNow: the knob's name on its page, in this patch (SUPERSAW's STACK gives the macros other jobs).
const char* needs(const int16_t* v, int p);
const char* nameNow(const int16_t* v, int p);

}  // namespace prism
}  // namespace engines

#endif
