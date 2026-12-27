#ifndef __ENGINES_METAL_H
#define __ENGINES_METAL_H

// The Metal engine: up to six oscillators at fixed inharmonic ratios, their ring-modulated pairs and noise, through a high-pass and two band-pass bands with their
// own decays. An open and a closed hat are one patch with DECAY locked per step; the lane is one object (kOneObject), so a closed hit chokes the open one. Phases
// reset and the noise is seeded per lane: every hit of a lane is the same. Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace metal {

// Append only, an index never reused: files store them.
enum Param : uint8_t {
    SET, TUNE, SPREAD, WAVE, RING, NOISE, HPF,                       // the cluster
    LO_FREQ, LO_RES, LO_DECAY, LO_LEVEL, HI_FREQ, HI_RES, HI_DECAY, HI_LEVEL,   // the two bands
    VEL_BRIGHT,                                                      // the cluster
    kParams
};
constexpr int kBandStride = HI_FREQ - LO_FREQ;   // the HI band's params = the LO band's + this

enum Set : uint8_t { k808, kCowbell, kPlate };   // the ratio tables (Metal.cpp)
enum Wave : uint8_t { kSquare, kTriangle };

// Units: TUNE (the lowest oscillator), the bands' FREQ and HPF (0: off) in tenths of a MIDI semitone (690 = A4 440 Hz). SPREAD 0..1000: 500 the set's own ratios,
// 0 all on TUNE, 1000 squares the ratios. RING, NOISE, LEVEL, RES 0..1000. DECAY: ms to -60 dB. VEL BRIGHT 0..1000: how much darker a soft hit is (0: only quieter).
constexpr float kDeclickMs = 1.5f;   // a re-strike fades the old voice out over this (kernel bounds: 1 to 2 ms)

extern const EngineDesc kDesc;

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;

}  // namespace metal
}  // namespace engines

#endif
