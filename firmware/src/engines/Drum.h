#ifndef __ENGINES_DRUM_H
#define __ENGINES_DRUM_H

// The Drum engine (design §2 "Drum" family, audit 02 §3): two layers, each a tone (sine, triangle) or a filtered noise (low, band, high pass),
// each with a pitch modulator (fall, sine, random) and one of three amp envelopes (linear, exponential, multi-peak for claps). Phase reset and
// per-lane seeded noise make every hit of a lane the same; a re-strike of the sounding lane is declicked over kDeclickMs. One object per lane
// (kOneObject): a new hit re-strikes the voice instead of taking another. Mono; COLOUR pans it.
#include "engines/Engine.h"

namespace engines {
namespace drum {

// Parameter indices. Append-only: a new parameter takes the next index, an index is never reused or moved (files store them).
enum Param : uint8_t {
    A_SRC, A_TUNE, A_BEND, A_TIME, A_SHAPE, A_ATTACK, A_DECAY, A_LEVEL,   // layer A: EXCITE top row, BODY top row
    B_SRC, B_TUNE, B_BEND, B_TIME, B_SHAPE, B_ATTACK, B_DECAY, B_LEVEL,   // layer B: the bottom rows
    A_MOD, B_MOD, A_RES, B_RES, A_PHASE, B_PHASE, A_SPACE, B_SPACE,       // deeper tab
    kParams
};
constexpr int kLayerStride = B_SRC - A_SRC;          // B's main params = A's + this
constexpr int kDeepStride  = B_MOD - A_MOD;          // B's deep params = A's + this

enum Source : uint8_t { kSine, kTri, kNoiseLp, kNoiseBp, kNoiseHp };
enum Shape  : uint8_t { kLinear, kExp, kMulti };
enum Mod    : uint8_t { kFall, kSineMod, kRandom };

// Units: TUNE in tenths of a MIDI semitone (690 = A4 440 Hz; for noise it is the filter's cutoff), BEND in tenths of a semitone (+ falls
// from above, - rises from below), TIME and DECAY in ms, ATTACK and SPACE in tenths of a ms, LEVEL and RES 0..1000, PHASE in 1/1000 cycle.
// DECAY is the time from the end of the attack (or of the last clap burst) to -60 dB.
constexpr float kDeclickMs   = 1.5f;   // a re-strike fades the old voice's last value out over this (kernel bounds: 1 to 2 ms)
constexpr int   kClapBursts  = 3;      // multi-peak: this many short bursts SPACE apart, then the main hit (so 4 peaks)

extern const EngineDesc kDesc;

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;
const Preset* findPreset(const char* name);

}  // namespace drum
}  // namespace engines

#endif
