#ifndef __ENGINES_GRAIN_H
#define __ENGINES_GRAIN_H

// The Grain engine: a cloud of short windowed pieces of one sample. POSITION is where the cloud reads, SCAN how fast
// that place moves (0 holds one moment, 100% is the sample's own speed whatever the pitch), SPRAY how far each grain
// strays. Stereo: WIDTH places each grain. Chords come from the host as notes, one voice each.
#include "engines/Engine.h"

namespace engines {
namespace grain {

// Append only, an index never reused: files store them.
enum Param : uint8_t {
    SAMPLE,
    POSITION,
    SPRAY,
    SCAN,
    SIZE,
    DENSITY,
    REVERSE,
    GAIN,   // the cloud
    TUNE,
    DETUNE,
    SHIMMER,
    WIDTH,
    ATTACK,
    DECAY,
    SUSTAIN,
    RELEASE,   // pitch, place and the envelope
    kParams
};

// Units: 0..1000 where nothing is said. SAMPLE is the library's number (app::SampleLib). POSITION: of the sample's
// length. SPRAY: up to half the sample either side, and the spacing from even (0) to loose (250 on). SCAN -2000..2000:
// thousandths of the sample's speed. SIZE: ms. DENSITY: grains at once, 1/4 (gaps) to kOverlap, log. REVERSE, SHIMMER:
// the share of grains played backwards, or an octave up. TUNE: tenths of a semitone from the sample's pitch at note 60
// (a root in its TAGS.TXT is brought to C first). DETUNE: up to a semitone a grain. ATTACK: ms, linear. DECAY (or to
// SUSTAIN), RELEASE: ms to -60 dB. SUSTAIN 0: a one-shot, the gate ignored. GAIN: 0.1 dB, 0..+24 dB: a sample's tail is
// quieter than COLOUR's LEVEL can lift.
constexpr int kGrains = 8;   // in one voice
constexpr int kOverlap = kGrains - 2;   // two stay free for a new note's first grains while the old note's close
constexpr float kDeclickMs = 1.5f;   // a re-strike lets the old note's grains close (kernel bounds: 1 to 2 ms)

extern const EngineDesc kDesc;

struct Preset {
    const char* name;
    int16_t v[kParams];
};
extern const Preset kPresets[];
extern const int kPresetCount;

}   // namespace grain
}   // namespace engines

#endif
