#ifndef __ENGINES_STRING_H
#define __ENGINES_STRING_H

// The String engine: the shared exciter (engines/Exciter.h) plucks a delay-line loop in SDRAM (the lane's arena, read
// and written in order). TUBE crossfades two taps: one period back, a string, and half a period back subtracted, a tube
// closed at one end (odd harmonics). POSITION is a comb on the excitation, DAMP a linear-phase loss filter (one sample
// of delay, so it never detunes). Coefficients are set at the hit, so every listen point is per hit. One object per
// lane (kOneObject): a new hit plucks the ringing string; a new pitch crossfades the taps over 1.5 ms. Mono; COLOUR
// pans.
#include "engines/Engine.h"

namespace engines {
namespace string {

// Append-only: files store the indices.
enum Param : uint8_t {
    HARDNESS,
    NOISE,
    BURST,
    VEL_HARD,
    TUNE,
    DECAY,
    DAMP,
    POSITION,
    TUBE,
    BOUNCE,
    RISE,
    SCATTER,
    NOISE_TONE,
    LET_GO,
    WOOD,
    BOX,
    ATTACK,   // the envelope over all of it (engines/Amp.h)
    AMP_DECAY,
    SUSTAIN,
    RELEASE,
    kParams
};

// TUNE: tenths of a MIDI semitone (690 = A4 440 Hz). DECAY: ms to -60 dB of the fundamental.
// DAMP 0..1000: 0 rings all harmonics alike, 1000 is darkest (a zero at Nyquist every pass).
// POSITION 0..1000: the string's middle (round) to the bridge (thin). TUBE 0..1000. The rest: engines/Exciter.h.

// Floats, a power of two so the indices wrap with a mask. A fundamental down to 21.6 Hz at 44.1 kHz; lower pitches are
// held there.
constexpr int kLine = 2048;
constexpr uint32_t kArenaBytes = kLine * sizeof(float);

extern const EngineDesc kDesc;

// log2 gain an octave (2.5 dB), from note 60, level past kKeyMaxOct: a high string comes round more often, so one pluck
// gives it more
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
