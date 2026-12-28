#ifndef __ENGINES_COLOUR_PARAMS_H
#define __ENGINES_COLOUR_PARAMS_H

// COLOUR's parameters without its DSP headers (engines/Colour.h has the stage), for the model and the file.
#include <stdint.h>

#include "engines/Engine.h"

namespace engines {
namespace colour {

// Append only.
enum Param : uint8_t {
    FILTER,
    RESO,
    ENV,
    DRIVE,
    LEVEL,
    PAN,
    REVERB,
    DELAY,
    ENV_DECAY,
    BITS,
    RATE,
    DRIFT,
    DUCK,
    LOUD,
    LOW,
    MID,
    HIGH,
    COMP,
    SLIDE,
    LOW_FREQ,
    HIGH_FREQ,
    LOW_CUT,
    TILT,
    WIDTH,
    kParams
};
// DUCK: how far the duck source pulls this sound down (fx/Duck.h; applied at the fader by FxSection, not in the stage).
// LOUD: the sound's level into DRIVE, dB under full scale, for DRIVE's level match. No knob: measured
// (tools/phrase_level.py), set by a preset or kit. 0: not known. SLIDE: a note held into the next glides to it over
// this many ms and is not struck again (audio/EngineLanes.h slide); 0: every note is struck. The lane keeps it when its
// sound changes; a kit brings it. The lane's strip (fx/lane/LaneStrip.h), after its slots and before its fader, the
// mix's like PAN and LEVEL, so presets don't carry it: LOW, MID, HIGH, COMP; LOW_FREQ, HIGH_FREQ: Hz, where LOW and
// HIGH turn; LOW_CUT: Hz (20: off); TILT: 0.1 dB between the middle and each end; WIDTH: percent.
constexpr int kOfSound = LOW;   // a preset file holds the values before this
// the lane keeps it when its sound changes
constexpr bool ofMix(int i) { return i == LEVEL || i == PAN || i >= kOfSound; }

extern const ParamDef kParamDefs[kParams];
extern const PageDef kPage;   // the COLOUR key's first face on every lane

// FILTER this near its centre is off: an endless encoder needs somewhere to rest
constexpr int16_t kDeadZone = 10;
constexpr bool filterOpen(int16_t filter) { return filter < -kDeadZone || filter > kDeadZone; }

// The stage's lane units for values `v` with the rungs in `mask` shed (engines/Colour.h cost()), for app/CostBridge.
constexpr int kShedRungs = 3;   // Rung's bits
float costOf(const int16_t* v, uint16_t mask);

// The gain that takes off what DRIVE adds, so DRIVE changes tone and not loudness: up to 23 dB on a quiet sound, almost
// none near full scale. With `loud` (LOUD) it is right within 1.5 dB; at 0 (songs without LOUD) one curve serves all,
// up to 8 dB out.
float driveCut(int drive, int loud = 0);

}   // namespace colour
}   // namespace engines

#endif
