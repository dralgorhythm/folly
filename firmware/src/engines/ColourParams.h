#ifndef __ENGINES_COLOUR_PARAMS_H
#define __ENGINES_COLOUR_PARAMS_H

// COLOUR's parameters without its DSP headers, for the model and the file.
#include <stdint.h>

#include "engines/Engine.h"

namespace engines {
namespace colour {

// Append-only.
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
// DUCK: how far the duck source pulls this sound down (fx/Duck.h; at the fader, by FxSection, not in the stage).
// LOUD: the sound's level into DRIVE, dB under full scale, 0: not known. No knob: measured (tools/phrase_level.py), set
// by a preset or kit.
// SLIDE: ms a note held into the next glides to it, without a new strike (audio/EngineLanes.h slide); 0: every note is
// struck. The lane keeps it when its sound changes; a kit brings it.
// The lane's strip (fx/lane/LaneStrip.h), after its slots and before its fader. It is the mix's, like PAN and LEVEL, so
// presets don't carry it: LOW, MID, HIGH, COMP; LOW_FREQ, HIGH_FREQ: Hz, where LOW and HIGH turn; LOW_CUT: Hz (20:
// off); TILT: 0.1 dB between the middle and each end; WIDTH: percent.
constexpr int kOfSound = LOW;   // a preset file holds the values before this
// the lane keeps it when its sound changes
constexpr bool ofMix(int i) { return i == LEVEL || i == PAN || i >= kOfSound; }

extern const ParamDef kParamDefs[kParams];
extern const PageDef kPage;   // the COLOUR key's first face

// FILTER this near its centre is off: an endless encoder needs somewhere to rest
constexpr int16_t kDeadZone = 10;
constexpr bool filterOpen(int16_t filter) { return filter < -kDeadZone || filter > kDeadZone; }

// The stage's lane units for `v` with the rungs in `mask` shed.
constexpr int kShedRungs = 3;
float costOf(const int16_t* v, uint16_t mask);

// Takes off what DRIVE adds, so DRIVE changes tone, not loudness: up to 23 dB on a quiet sound, almost none near full
// scale. Right within 1.5 dB with `loud` (LOUD); at 0 one curve serves all, up to 8 dB out.
float driveCut(int drive, int loud = 0);

}   // namespace colour
}   // namespace engines

#endif
