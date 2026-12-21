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
constexpr int kShedRungs = 4;   // Rung's bits: bits, rate, drive, filter quality
float costOf(const int16_t* v, uint16_t mask);

}  // namespace colour
}  // namespace engines

#endif
