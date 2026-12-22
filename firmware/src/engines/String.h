#ifndef __ENGINES_STRING_H
#define __ENGINES_STRING_H

// The String engine (design §2 "Body" family: "String and Tube are one waveguide"): the shared exciter (engines/Exciter.h) plucks or strikes a
// delay-line loop, the first delay line in SDRAM (the lane's arena, read and written sequentially). One knob, TUBE, morphs the loop from a
// string (every harmonic) to a tube closed at one end (odd harmonics only) at the same pitch: the loop reads two taps, one period back with a
// plus sign and half a period back with a minus sign, and TUBE crossfades them. STRIKE POSITION is a comb on the excitation (the same strike
// again, a fraction of a period late, subtracted), DAMP a linear-phase loss filter in the loop (exactly one sample of delay, so it never
// detunes), DECAY the fundamental's -60 dB time. Coefficients are set at the hit, so every listen point is per hit (design §4). One object per
// lane (kOneObject): a new hit plucks the string that is still ringing; a new pitch crossfades the loop's taps over 1.5 ms. Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace string {

// Parameter indices. Append-only: a new parameter takes the next index, an index is never reused or moved (files store them).
enum Param : uint8_t {
    HARDNESS, NOISE, BURST, VEL_HARD,         // EXCITE: the shared exciter
    TUNE, DECAY, DAMP, POSITION, TUBE,        // BODY: the waveguide
    kParams
};

// Units: TUNE in tenths of a MIDI semitone (690 = A4 440 Hz). DECAY: ms from the hit to -60 dB of the fundamental. DAMP 0..1000: 0 rings
// every harmonic as long as the fundamental, 1000 is the loss filter's darkest (a zero at Nyquist every pass). POSITION 0..1000: the middle
// of the string (round, odd harmonics) to next to the bridge (thin). TUBE 0..1000: string to tube. The exciter's four: engines/Exciter.h.

// The loop's line: floats in the lane's arena, a power of two so the read and write indices wrap with a mask. 2048 holds a period of
// 2044 samples, a fundamental of 21.6 Hz at 44.1 kHz (23.5 Hz at 48 kHz): under E0. Lower pitches are held at that.
constexpr int kLine = 2048;
constexpr uint32_t kArenaBytes = kLine * sizeof(float);

extern const EngineDesc kDesc;

// One pluck gives a high string more: it comes round more often. So a note's gain falls with its key, from note 60 and level past the ends.
constexpr float kKeyFall = 0.415f, kKeyMaxOct = 3.0f;   // log2 of a gain, an octave: 2.5 dB, as measured over 33 presets, C2 to C6
constexpr float keyGain(float oct) { return -kKeyFall * (oct < -kKeyMaxOct ? -kKeyMaxOct : oct > kKeyMaxOct ? kKeyMaxOct : oct); }   // log2
constexpr int keyTrim(float note) {   // what that takes from a note, 0.1 dB
    const float x = -60.206f * keyGain((note - 60.0f) * (1.0f / 12.0f));
    return (int)(x < 0.0f ? x - 0.5f : x + 0.5f);
}

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;
const Preset* findPreset(const char* name);

}  // namespace string
}  // namespace engines

#endif
