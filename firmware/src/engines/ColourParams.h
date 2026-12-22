#ifndef __ENGINES_COLOUR_PARAMS_H
#define __ENGINES_COLOUR_PARAMS_H

// COLOUR's parameter indices on their own (engines/Colour.h has the stage), so the model and the file can name LEVEL and the sends without
// the DSP headers (X04's type flip: the model folds today's levels and sends into these).
#include <stdint.h>

#include "engines/Engine.h"

namespace engines {
namespace colour {

// Append-only, as every parameter table.
enum Param : uint8_t { FILTER, RESO, ENV, DRIVE, LEVEL, PAN, REVERB, DELAY, ENV_DECAY, BITS, RATE, DRIFT, DUCK, kParams };
// DUCK: how far the duck source's starts pull this sound down (fx/Duck.h; applied at the fader by FxSection, not in the stage)

extern const ParamDef kParamDefs[kParams];
extern const PageDef kPage;      // the eight on the COLOUR key: face one of COLOUR on every lane (app/modes/Views.h kFaceColour)
extern const PageDef kDeepPage;  // ENV DECAY, BITS, RATE, DRIFT

// The stage's lane units for values `v` with the shed rungs in `mask` taken (engines/Colour.h cost() after shed(), Rung bits), for the
// cost model, which does not include the DSP headers (app/CostBridge).
constexpr int kShedRungs = 3;   // Rung's bits: bits, rate, filter quality
float costOf(const int16_t* v, uint16_t mask);

// DRIVE's output cut (gain, 0..1] at knob value `drive`: the clipper lifts a typical lane by up to 17 dB, and the cut takes the same off, so
// DRIVE changes a lane's tone and not its place in the mix. A quiet lane still gains a little and one near full scale loses a little.
float driveCut(int drive);

// Sounds saved before 2026-12-22 (project, kit and preset files): DRIVE had no cut, and BITS ran 16 down to 2 bits, its first 40% silent.
// These keep them as they sounded: the cut goes into the trim, and BITS names the same depth (0, off, where it was over 10 bits).
int16_t bitsFromOld(int16_t bits);
int driveTrim(int drive);   // what driveCut takes, 0.1 dB, 0 or more

}  // namespace colour
}  // namespace engines

#endif
