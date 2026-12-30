#ifndef __ENGINES_MODAL_H
#define __ENGINES_MODAL_H

// The Modal engine: the shared exciter (engines/Exciter.h) strikes up to twelve resonant modes at a material's ratios.
// Coefficients are set at the hit (per block costs three times as much), so every listen point is per hit. One object
// per lane (kOneObject): a new hit strikes the body still ringing, so a re-strike needs no declick. Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace modal {

// Append-only: files store the indices.
enum Param : uint8_t {
    HARDNESS,
    NOISE,
    BURST,
    VEL_HARD,
    MATERIAL,
    TUNE,
    STRETCH,
    DECAY,
    DAMP,
    POSITION,
    BEND,
    BEND_TIME,
    BOUNCE,
    RISE,
    SCATTER,
    NOISE_TONE,
    ATTACK,   // the envelope over all of it (engines/Amp.h)
    AMP_DECAY,
    SUSTAIN,
    RELEASE,
    kParams
};

enum Material : uint8_t { kMembrane, kTabla, kBar, kMarimba, kBell };

// TUNE: tenths of a MIDI semitone (690 = A4 440 Hz), the lowest mode (a bell's hum).
// STRETCH 0..1000: 500 the material's own ratios, 0 all on TUNE, 1000 squares the ratios.
// DECAY: ms to -60 dB of the lowest mode. DAMP 0..1000: at 0 all modes ring alike, at 1000 the decay falls with the
// ratio squared.
// POSITION 0..1000: centre to edge. BEND: tenths of a semitone the pitch starts off TUNE; BEND TIME: ms to 1/1000 of
// it.
// The rest: engines/Exciter.h.

extern const EngineDesc kDesc;

struct Preset {
    const char* name;
    int16_t v[kParams];
};
extern const Preset kPresets[];
extern const int kPresetCount;

}   // namespace modal
}   // namespace engines

#endif
