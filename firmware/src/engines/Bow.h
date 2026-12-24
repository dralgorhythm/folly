#ifndef __ENGINES_BOW_H
#define __ENGINES_BOW_H

// The Bow engine: friction and breath. One string (or pipe) cut in two at the place it is driven, two delay lines in the lane's arena, and three
// hands that keep it sounding: BOW's hair sticks to a string and slips, REED is a valve that opens with the pressure across it, FLUTE is a jet
// that tips over an edge. A held note lives: PRESS and PLACE change its tone while it sounds, as a hand does. One object per lane (kOneObject):
// a new note takes over the string that is still moving, so a line is legato and GLIDE slides it. Mono; COLOUR pans.
// Behind DBOY_BOW, off (docs/board_checks/bow.md).
#include "engines/Engine.h"

#ifndef DBOY_BOW
#define DBOY_BOW 0
#endif

namespace engines {
namespace bow {

// Parameter indices. Append-only: a new parameter takes the next index, an index is never reused or moved (files store them).
enum Param : uint8_t {
    HAND, PRESS, PLACE, AIR, VIBRATO, SPEED, GLIDE, VEL_PRESS,      // HAND: what drives the string
    TUNE, BRIGHT, BODY, SIZE, ATTACK, DECAY, SUSTAIN, RELEASE,      // BODY: the string, its wood and the stroke
    kParams
};
enum Hand : uint8_t { kBow, kReed, kFlute, kHands };

// The two lines: floats, a power of two each, with a guard before each that repeats its end, so a control block's reads never wrap. The one to
// the bridge is the shorter part of any string, so it has half the room. They hold a bowed note down to about 39 Hz; a lower one sounds an octave up.
constexpr int kNeck = 1024, kBridge = kNeck / 2, kGuard = 64;
constexpr uint32_t kArenaBytes = (kNeck + kBridge + 2 * kGuard) * sizeof(float);

extern const EngineDesc kDesc;

struct Preset { const char* name; int16_t v[kParams]; };
extern const Preset kPresets[];
extern const int kPresetCount;

}  // namespace bow
}  // namespace engines

#endif
