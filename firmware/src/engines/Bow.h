#ifndef __ENGINES_BOW_H
#define __ENGINES_BOW_H

// The Bow engine: a string (or pipe) split where it is driven into two delay lines in the lane's arena, kept sounding
// by one of three hands: BOW, REED or FLUTE. One object per lane (kOneObject): a new note takes over the moving string,
// so a line is legato and GLIDE slides it. Mono; COLOUR pans.
#include "engines/Engine.h"

namespace engines {
namespace bow {

// Append-only: files store the indices.
enum Param : uint8_t {
    HAND,
    PRESS,
    PLACE,
    AIR,
    VIBRATO,
    SPEED,
    GLIDE,
    VEL_PRESS,
    TUNE,
    BRIGHT,
    BODY,
    SIZE,
    ATTACK,
    DECAY,
    SUSTAIN,
    RELEASE,
    kParams
};
enum Hand : uint8_t { kBow, kReed, kFlute, kHands };

// Floats, a power of two each. The guard before each repeats its end, so a control block's reads never wrap. The
// bridge's part is the shorter. Down to about 39 Hz; a lower note sounds an octave up.
constexpr int kNeck = 1024, kBridge = kNeck / 2, kGuard = 64;
constexpr uint32_t kArenaBytes = (kNeck + kBridge + 2 * kGuard) * sizeof(float);

extern const EngineDesc kDesc;

struct Preset {
    const char* name;
    int16_t v[kParams];
};
extern const Preset kPresets[];
extern const int kPresetCount;

}   // namespace bow
}   // namespace engines

#endif
