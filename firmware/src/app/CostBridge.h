#ifndef __APP_COST_BRIDGE_H
#define __APP_COST_BRIDGE_H

#include "app/Model.h"
#include "app/Fmt.h"
#include "app/Toasts.h"
#include "cost/Degrade.h"

// The cost model (firmware/src/cost) read from a project's sounds: each synth lane's engine row (compile + cost), a sampler's voices, COLOUR.
// The UI uses it for the MIXER's cost meter and the knob badges; the instrument builds its degrade ladder from the same descriptions, so
// the ladder the MIXER shows is the one the governor walks.
namespace app {

// What the firmware runs (FW_COST in the mockup): cores and drives at x2, silent slots skipped.
constexpr cost::Settings kFwCost = {2, 2, true};

cost::PartDesc partDesc(const Project& pj, int part, uint8_t priorityOverride = 0xFF);
void recolourDesc(const Project& pj, int part, cost::PartDesc& d);   // the same from `d`, the sound's partDesc before only its COLOUR or amp moved: the engine's patch is not compiled again (a card can move every lane's COLOUR in one block)
cost::PartDesc fxDesc(const Project& pj);   // the shared effects, the ladder's last part (index kSounds)
float fxCostOf(const Project& pj);
// Takes voices off a part until the part (its amp included) and the shared effects fit the voice budget on their own (a part keeps at least one).
// Returns the voices it ends with. Used when a preset is loaded: its recommended voices plus its effects can ask for more than the CPU has.
int fitVoicesToBudget(Project& pj, int part);
// The shared effects some effects settings use (cost::FxBit mask): any part's send to the delay, reverb, chorus, or the compressor on.
uint8_t fxMaskOf(const Project& pj, uint32_t idleParts = 0);   // (`idleParts`: a bit per part whose sends do not count)
float partCost(const Project& pj, int part);
float voiceTotal(const Project& pj);        // in voice units, as set (before any degrade); a part no lane plays adds nothing

// The degrade ladder over the parts, and a part with the first `level` steps applied.
struct Ladder {
    cost::Step steps[cost::kMaxSteps];
    int count = 0;
};
void buildLadder(const Project& pj, Ladder& out);
void buildLadder(const Project& pj, const cost::PartDesc* sounds, Ladder& out);   // the same from every sound's partDesc, when the caller holds them
cost::PartDesc degradedPart(const Project& pj, int part, const Ladder& l, int level);
float effTotal(const Project& pj, const Ladder& l, int level);
void describeStep(Text& out, const cost::Step& s);   // "A: unison off (-0.23)"
extern const char* const kActionNames[];


}  // namespace app

#endif
