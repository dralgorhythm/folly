#ifndef __ENGINES_GRAIN_H
#define __ENGINES_GRAIN_H

// The Grain engine (design section 2, "Sample" family; N06 #155): a cloud of short windowed pieces of one sample, at most kGrains of them at
// once in a voice. POSITION says where in the sample the cloud reads, SCAN how fast that place moves (0 holds one moment for as long as the
// note lasts, 100% is the sample at its own speed whatever the pitch), SPRAY how far each grain strays from it. SIZE and DENSITY make the
// texture, from an even stutter with gaps to a smooth pad. Stereo: WIDTH places each grain. Polyphonic: chords come from the host as notes, one
// voice each.
#include "engines/Engine.h"

namespace engines {
namespace grain {

// Parameter indices. Append-only: a new parameter takes the next index, an index is never reused or moved (files store them).
enum Param : uint8_t {
    SAMPLE, POSITION, SPRAY, SCAN, SIZE, DENSITY, REVERSE, GAIN,            // EXCITE: the cloud
    TUNE, DETUNE, SHIMMER, WIDTH, ATTACK, DECAY, SUSTAIN, RELEASE,          // BODY: pitch, place and the envelope
    kParams
};

// Units: SAMPLE is the library's number (app::SampleLib), as a sampler sound's. POSITION 0..1000 of the sample's length; SPRAY 0..1000: each
// grain starts up to half the sample either side, and the grains' spacing goes from even (0) to loose (250 on). SCAN -2000..2000: thousandths of the sample's own speed. SIZE: ms. DENSITY 0..1000: grains
// sounding at once, 1/4 (gaps) to kOverlap on a log scale. REVERSE, SHIMMER 0..1000: the
// share of grains that play backwards, or an octave up. TUNE: tenths of a semitone from the sample's own pitch at note 60 (a pitched sample
// with a root in its TAGS.TXT is brought to C first). DETUNE 0..1000: each grain up to a semitone off. ATTACK: ms, linear. DECAY: ms from the
// attack's top to -60 dB (or to SUSTAIN). SUSTAIN 0 is a one-shot (the gate is ignored). RELEASE: ms to -60 dB after release(). GAIN: tenths of a dB (0..+24 dB): a cloud held in
// a sample's tail is as quiet as the tail, past what COLOUR's LEVEL can lift.
constexpr int kGrains = 8;            // grains in one voice at most (design section 2)
constexpr int kOverlap = kGrains - 2;   // the densest cloud: two stay free for a new note's first grains while the old note's close
constexpr float kDeclickMs = 1.5f;    // a re-strike lets the old note's grains close, so nothing steps (kernel bounds: 1 to 2 ms)

extern const EngineDesc kDesc;

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;
const Preset* findPreset(const char* name);

}  // namespace grain
}  // namespace engines

#endif
