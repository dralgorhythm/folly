#ifndef __COST_FX_COST_H
#define __COST_FX_COST_H

#include <stdint.h>

#include "cost/CostTable.h"

<<<<<<< HEAD
// What the effects in use cost, from the table. The amp is a mono insert.
=======
// What the effects cost, in the cost model's own unit (one plain voice = 1.0). For the CATHODE engine, measured on the host as ratios against a voice in the same build;
// for the lean voice, on the board (LeanCostTable.h). The governor reads real cycles, so a wrong
// figure only mis-orders the degrade ladder. The amp is a mono insert with no oversampling (its models other than Crunch are scaled from the Crunch measurement).
>>>>>>> origin/main
namespace cost {

enum FxBit : uint8_t { kFxDelay = 1, kFxReverb = 2, kFxChorus = 4, kFxComp = 8 };

inline float fxCost(uint8_t mask) {
    return ((mask & kFxDelay) ? kCostDelay : 0.0f) + ((mask & kFxReverb) ? kCostReverb : 0.0f) + ((mask & kFxChorus) ? kCostChorus : 0.0f) +
           ((mask & kFxComp) ? kCostComp : 0.0f);
}
// The amp's LITE voicing (fx/AmpLite.h, perf audit W17), whatever the model: its share of crunch, measured on the board (K6: crunch at 50 on
// one insert, 4.43 u full, 1.19 u held at LITE)
constexpr float kAmpLiteShare = 0.27f;
inline float ampCost(uint8_t model, bool lite = false) {
    if (model == 0) return 0.0f;
    return lite ? kCostAmp[2] * kAmpLiteShare : kCostAmp[model > 4 ? 4 : model];
}

}  // namespace cost

#endif
