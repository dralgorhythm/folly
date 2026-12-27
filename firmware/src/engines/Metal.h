#ifndef __ENGINES_METAL_H
#define __ENGINES_METAL_H

// The Metal engine (design §2 "Drum" family, audit 02 §3 item 6): a cluster of up to six oscillators at fixed inharmonic ratios (the 808's six
// squares, the 808 cowbell's two, or a struck plate's six), mixed with their ring-modulated pairs and with noise, then split into two band-pass
// bands that each have their own decay, after one high-pass. Hats, cymbals, cowbell, bells. Open and closed hats are one patch with a decay
// locked per step (or the DECAY listen); a closed hit on an open hat's lane chokes it, because the lane is one object (kOneObject) and a new hit
// re-strikes it, declicked over kDeclickMs. Phases reset and the noise is seeded per lane, so every hit of a lane is the same. Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace metal {

// Parameter indices. Append-only: a new parameter takes the next index, an index is never reused or moved (files store them).
enum Param : uint8_t {
    SET, TUNE, SPREAD, WAVE, RING, NOISE, HPF,                       // EXCITE: the cluster
    LO_FREQ, LO_RES, LO_DECAY, LO_LEVEL, HI_FREQ, HI_RES, HI_DECAY, HI_LEVEL,   // BODY: the two bands, a row each
    VEL_BRIGHT,                                                      // EXCITE
    kParams
};
constexpr int kBandStride = HI_FREQ - LO_FREQ;   // the HI band's params = the LO band's + this

enum Set : uint8_t { k808, kCowbell, kPlate };   // the ratio tables (Metal.cpp)
enum Wave : uint8_t { kSquare, kTriangle };

// Units: TUNE, the bands' FREQ and HPF in tenths of a MIDI semitone (690 = A4 440 Hz; HPF 0 is off). TUNE is the cluster's lowest oscillator.
// SPREAD 0..1000: 500 is the set's own ratios, 0 puts every oscillator on TUNE, 1000 squares the ratios. RING, NOISE, LEVEL, RES 0..1000.
// DECAY: ms from the hit to -60 dB. VEL BRIGHT 0..1000: how much darker a soft hit is than a hard one (the bands stand lower; 0: only quieter).
constexpr float kDeclickMs = 1.5f;   // a re-strike fades the old voice's last value out over this (kernel bounds: 1 to 2 ms)

extern const EngineDesc kDesc;

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;

}  // namespace metal
}  // namespace engines

#endif
