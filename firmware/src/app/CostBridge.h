#ifndef __APP_COST_BRIDGE_H
#define __APP_COST_BRIDGE_H

#include "app/Model.h"
#include "app/Fmt.h"
#include "app/Toast.h"
#include "cost/Degrade.h"

// The cost model (firmware/src/cost) read from a project's sounds. The MIXER's meter, the knob badges and the governor use the same descriptions, so the
// ladder shown is the one walked.
namespace app {

cost::PartDesc partDesc(const Project& pj, int part, uint8_t priorityOverride = 0xFF);
cost::PartDesc partDesc(const Project& pj, int part, const Sound& so);   // playing `so`
void recolourDesc(const Project& pj, int part, const Sound& so, cost::PartDesc& d);   // from `d`, when only COLOUR or the amp moved: the engine's patch is not compiled again (a card can move every lane's COLOUR in one block)
cost::PartDesc fxDesc(const Project& pj);   // the ladder's last part (index kSounds)
float fxCostOf(const Project& pj);
// Takes voices off a part until it, its amp and the shared effects fit the voice budget, down to one. Returns the voices left.
int fitVoicesToBudget(Project& pj, int part);
// The shared effects in use (cost::FxBit mask).
uint8_t fxMaskOf(const Project& pj, uint32_t idleParts = 0);   // `idleParts`: a bit per part whose sends do not count
float partCost(const Project& pj, int part);
float voiceTotal(const Project& pj);        // in voice units, before any degrade; a part no lane plays adds nothing

struct Ladder {
    cost::Step steps[cost::kMaxSteps];
    int count = 0;
};
void buildLadder(const Project& pj, Ladder& out);
void buildLadder(const Project& pj, const cost::PartDesc* sounds, Ladder& out);   // `sounds`: every sound's partDesc
cost::PartDesc degradedPart(const Project& pj, int part, const Ladder& l, int level);
float effTotal(const Project& pj, const Ladder& l, int level);
void describeStep(Text& out, const cost::Step& s);   // "A: less detail (-0.23)"
extern const char* const kActionNames[];


}  // namespace app

#endif
