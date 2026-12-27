#ifndef __ENGINES_COLOUR_PARAMS_H
#define __ENGINES_COLOUR_PARAMS_H

// COLOUR's parameter indices on their own (engines/Colour.h has the stage), so the model and the file can name LEVEL and the sends without
// the DSP headers (X04's type flip: the model folds today's levels and sends into these).
#include <stdint.h>

#include "engines/Engine.h"

namespace engines {
namespace colour {

// Append-only, as every parameter table.
enum Param : uint8_t { FILTER, RESO, ENV, DRIVE, LEVEL, PAN, REVERB, DELAY, ENV_DECAY, BITS, RATE, DRIFT, DUCK, LOUD, LOW, MID, HIGH, COMP, SLIDE, LOW_FREQ, HIGH_FREQ, LOW_CUT, TILT, WIDTH, kParams };
// DUCK: how far the duck source's starts pull this sound down (fx/Duck.h; applied at the fader by FxSection, not in the stage)
// LOUD: how loud the sound runs into DRIVE, in dB under full scale, for DRIVE's level match. No knob: it is the sound's, measured with its trim
// (tools/phrase_level.py) and brought by a preset or a kit. 0: not known.
// LOW, MID, HIGH, COMP: the lane's strip (fx/lane/LaneStrip.h), after its slots and before its fader. They are the mix's, as PAN and LEVEL are: a preset
// neither carries nor changes them.
// SLIDE: 0, every note is struck; else a note held into the next one glides to it over this many ms, and is not struck again (audio/EngineLanes.h slide).
// How the lane plays, not what it plays: the lane keeps it when its sound changes, and a kit brings it.
// LOW_FREQ, HIGH_FREQ: the strip's two corners in Hz, under which LOW works and over which HIGH does. The mix's, as LOW and HIGH are.
// LOW_CUT, TILT, WIDTH: the rest of the strip, the mix's too: Hz (20 is off), tenths of a dB between its two ends' levels and the middle, percent.
constexpr int kOfSound = LOW;   // what a preset file holds of COLOUR
constexpr bool ofMix(int i) { return i == LEVEL || i == PAN || i >= kOfSound; }   // the lane keeps it when its sound changes

extern const ParamDef kParamDefs[kParams];
extern const PageDef kPage;      // the eight on the COLOUR key: face one of COLOUR on every lane (app/modes/Views.h kFaceColour)

// FILTER within this of its centre is off: an endless encoder needs somewhere to rest
constexpr int16_t kDeadZone = 10;
constexpr bool filterOpen(int16_t filter) { return filter < -kDeadZone || filter > kDeadZone; }

// The stage's lane units for values `v` with the shed rungs in `mask` taken (engines/Colour.h cost() after shed(), Rung bits), for the
// cost model, which does not include the DSP headers (app/CostBridge).
constexpr int kShedRungs = 3;   // Rung's bits: bits, rate, filter quality
float costOf(const int16_t* v, uint16_t mask);

// DRIVE's output cut (a gain) at knob value `drive`, so DRIVE changes a lane's tone and not its place in the mix. What the clipper adds hangs on
// how loud the sound is: up to 23 dB on a quiet one, next to nothing near full scale. With `loud` (LOUD) the cut takes off what that sound
// gains, within 1.5 dB over the whole knob; at 0 it is one curve for all, up to 8 dB out, and what every song from before LOUD plays with.
float driveCut(int drive, int loud = 0);

}  // namespace colour
}  // namespace engines

#endif
