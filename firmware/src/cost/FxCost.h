#ifndef __COST_FX_COST_H
#define __COST_FX_COST_H

#include <stdint.h>

#include "cost/CostTable.h"

// What the effects in use cost, from the table. The amp is a mono insert.
namespace cost {

enum FxBit : uint8_t { kFxDelay = 1, kFxReverb = 2, kFxChorus = 4, kFxComp = 8 };

inline float fxCost(uint8_t mask) {
    return ((mask & kFxDelay) ? kCostDelay : 0.0f) + ((mask & kFxReverb) ? kCostReverb : 0.0f) + ((mask & kFxChorus) ? kCostChorus : 0.0f) +
           ((mask & kFxComp) ? kCostComp : 0.0f);
}
inline float ampCost(uint8_t model, bool lite = false) {
    if (model == 0) return 0.0f;
    return lite ? kCostAmpLite : kCostAmp[model > 4 ? 4 : model];
}

}  // namespace cost

#endif
