#ifndef __ENGINES_METAL_H
#define __ENGINES_METAL_H

// The Metal engine: up to six oscillators at fixed inharmonic ratios, their ring-modulated pairs and noise, through a
// high-pass and two band-pass bands with their own decays. An open and a closed hat are one patch with DECAY locked per
// step; the lane is one object (kOneObject), so a closed hit chokes the open one. A lane's hits are identical. Mono;
// COLOUR pans.
#include "engines/Engine.h"
#include "engines/EngineDsp.h"

namespace engines {
namespace metal {

// Append-only: files store the indices.
enum Param : uint8_t {
    SET,
    TUNE,
    SPREAD,
    WAVE,
    RING,
    NOISE,
    HPF,
    LO_FREQ,
    LO_RES,
    LO_DECAY,
    LO_LEVEL,
    HI_FREQ,
    HI_RES,
    HI_DECAY,
    HI_LEVEL,
    VEL_BRIGHT,
    ATTACK,   // the envelope over all of it (engines/Amp.h)
    AMP_DECAY,
    SUSTAIN,
    RELEASE,
    kParams
};
constexpr int kBandStride = HI_FREQ - LO_FREQ;

enum Set : uint8_t { k808, kCowbell, kPlate };
enum Wave : uint8_t { kSquare, kTriangle };

// TUNE (the lowest oscillator), the bands' FREQ, HPF (0: off): tenths of a MIDI semitone (690 = A4 440 Hz).
// SPREAD 0..1000: 500 the set's own ratios, 0 all on TUNE, 1000 squares the ratios. RING, NOISE, LEVEL, RES 0..1000.
// DECAY: ms to -60 dB. VEL BRIGHT 0..1000: how much darker a soft hit is (0: only quieter).
using dsp::kDeclickMs;

extern const EngineDesc kDesc;

struct Preset {
    const char* name;
    int16_t v[kParams];
};
extern const Preset kPresets[];
extern const int kPresetCount;

}   // namespace metal
}   // namespace engines

#endif
