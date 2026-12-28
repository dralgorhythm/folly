#ifndef __ENGINES_DRUM_H
#define __ENGINES_DRUM_H

// The Drum engine: two layers, each a tone or a filtered noise with a pitch modulator and an amp envelope. Phase reset
// and per-lane seeded noise make every hit of a lane the same. One object per lane (kOneObject): a new hit re-strikes
// the voice, declicked over kDeclickMs. Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace drum {

// Append only, an index never reused: files store them.
enum Param : uint8_t {
    A_SRC,
    A_TUNE,
    A_BEND,
    A_TIME,
    A_SHAPE,
    A_ATTACK,
    A_DECAY,
    A_LEVEL,   // layer A
    B_SRC,
    B_TUNE,
    B_BEND,
    B_TIME,
    B_SHAPE,
    B_ATTACK,
    B_DECAY,
    B_LEVEL,   // layer B
    A_MOD,
    B_MOD,
    A_RES,
    B_RES,
    A_PHASE,
    B_PHASE,
    A_SPACE,
    B_SPACE,   // deeper tab
    kParams
};
constexpr int kLayerStride = B_SRC - A_SRC;   // B's main params = A's + this
constexpr int kDeepStride = B_MOD - A_MOD;   // B's deep params = A's + this

enum Source : uint8_t { kSine, kTri, kNoiseLp, kNoiseBp, kNoiseHp };
enum Shape : uint8_t { kLinear, kExp, kMulti };
enum Mod : uint8_t { kFall, kSineMod, kRandom };

// Units: TUNE in tenths of a MIDI semitone (690 = A4 440 Hz; for noise the filter's cutoff), BEND in tenths of a
// semitone (+ falls from above, - rises from below), TIME and DECAY ms, ATTACK and SPACE 0.1 ms, LEVEL and RES 0..1000,
// PHASE 1/1000 cycle. DECAY runs from the attack's end (or the last clap burst) to -60 dB.
constexpr float kDeclickMs = 1.5f;   // kernel bounds: 1 to 2 ms
constexpr int kClapBursts = 3;   // short bursts SPACE apart before the main hit (4 peaks)

extern const EngineDesc kDesc;

struct Preset {
    const char* name;
    int16_t v[kParams];
};
extern const Preset kPresets[];
extern const int kPresetCount;

}   // namespace drum
}   // namespace engines

#endif
