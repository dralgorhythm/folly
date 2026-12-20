#ifndef __ENGINES_CATHODE_H
#define __ENGINES_CATHODE_H

// CATHODE's table: its 72 values (the nine synth pages, eight knobs each, in page order) and its pages, as C3 rows. Data only, so every
// kernel build links it and paramsOf() serves it. The voice that plays them is the lean voice; its row (kDesc: compile, start, render) lives with
// it in lean/LeanEngine.cpp, because the patch maker, the shared tables and the voice are the host's, not a kernel's (host rows: audio/HostRows.h).
// Index = page * 8 + knob, the same layout as app/Params.h's synth pages, which test_app pins knob for knob against this table.
#include "engines/Engine.h"

namespace engines {
namespace cathode {

constexpr int kPageKnobs = 8;
constexpr int kParams = 9 * kPageKnobs;   // OSC 1, OSC 2, SUB, FILTER 1, FILTER 2, GRIT, AMP ENV, MOD, GLOBAL
extern const ParamDef kParamDefs[kParams];
extern const PageDef kPages[];
extern const uint8_t kPageCount;
extern const EngineDesc kDesc;   // defined by the host (lean/LeanEngine.cpp): a kernel build that names it does not link

}  // namespace cathode
}  // namespace engines

#endif
