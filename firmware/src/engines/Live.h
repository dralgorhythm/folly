#ifndef __ENGINES_LIVE_H
#define __ENGINES_LIVE_H

// LIVE: what Folly hears (audio/Strip.h) as a lane's sound: now, some time ago, or one of the last sounds played,
// forwards or backwards, at any pitch. A sound that a World names plays however old it is; one that is gone is silence.
#include "engines/Engine.h"

namespace engines {
namespace live {

// Append-only: files store the indices.
enum Param : uint8_t { PLAYS, WHEN, REVERSE, TUNE, ATTACK, DECAY, SUSTAIN, RELEASE, kParams };
enum Plays : uint8_t { ON_STEPS, ALWAYS };
enum When : uint8_t { NOW, STEP, TWO_STEPS, BEAT, TWO_BEATS, BAR, HIT1, LOW = HIT1 + 8, MID, HIGH, kWhens };

extern const EngineDesc kDesc;
struct Preset {
    const char* name;
    int16_t v[kParams];
};
extern const Preset kPresets[];
extern const int kPresetCount;

}   // namespace live
}   // namespace engines
#endif
