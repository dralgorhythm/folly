#ifndef __ENGINES_STRING_H
#define __ENGINES_STRING_H

// The String engine: the shared exciter (engines/Exciter.h) plucks a delay-line loop in SDRAM (the lane's arena, read
// and written in order). TUBE morphs it from a string (every harmonic) to a tube closed at one end (odd ones only) at
// the same pitch, by crossfading two taps: one period back, and half a period back subtracted. POSITION is a comb on
// the excitation, DAMP a linear-phase loss filter (exactly one sample of delay, so it never detunes). Coefficients are
// set at the hit, so every listen point is per hit. One object per lane (kOneObject): a new hit plucks the ringing
// string; a new pitch crossfades the taps over 1.5 ms. Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace string {

// Append only, an index never reused: files store them.
enum Param : uint8_t {
    HARDNESS,
    NOISE,
    BURST,
    VEL_HARD,   // the shared exciter
    TUNE,
    DECAY,
    DAMP,
    POSITION,
    TUBE,   // the waveguide
    BOUNCE,
    RISE,
    SCATTER,
    NOISE_TONE,   // the exciter
    LET_GO,
    WOOD,
    BOX,   // the paw, and the box the string is strung on
    kParams
};

// Units: TUNE in tenths of a MIDI semitone (690 = A4 440 Hz). DECAY: ms to -60 dB of the fundamental. DAMP 0..1000: 0
// rings all harmonics alike, 1000 is darkest (a zero at Nyquist every pass). POSITION 0..1000: the string's middle
// (round, odd harmonics) to the bridge (thin). TUBE 0..1000. The rest: engines/Exciter.h.

// Floats in the lane's arena, a power of two so the indices wrap with a mask. A fundamental down to 21.6 Hz at 44.1 kHz
// (23.5 at 48); lower pitches are held there.
constexpr int kLine = 2048;
constexpr uint32_t kArenaBytes = kLine * sizeof(float);

extern const EngineDesc kDesc;

// A high string comes round more often, so one pluck gives it more: a note's gain falls with its key, from note 60, and
// is level past kKeyMaxOct. log2 of a gain, an octave: 2.5 dB, measured over 33 presets, C2 to C6
constexpr float kKeyFall = 0.415f, kKeyMaxOct = 3.0f;
// log2
constexpr float keyGain(float oct) {
    return -kKeyFall * (oct < -kKeyMaxOct ? -kKeyMaxOct : oct > kKeyMaxOct ? kKeyMaxOct : oct);
}

struct Preset {
    const char* name;
    int16_t v[kParams];
};
extern const Preset kPresets[];
extern const int kPresetCount;

}   // namespace string
}   // namespace engines

#endif
