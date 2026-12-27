// The firmware's own synth lanes (NEW, the demo sets, stress, the exact scene): CATHODE's patches, translated to PRISM once (N-C5 #368) and
// kept here since. One sound per CATHODE patch, named by the first lane that played it.
#ifndef __APP_FACTORY_PRISM_H
#define __APP_FACTORY_PRISM_H

#include <stdint.h>

#include "engines/Prism.h"

namespace app::factory_prism {

// A CATHODE lock on a lane that plays `sound` (key: page * 8 + slot, the factory builders' cat()) as the PRISM lock(s) it becomes. A
// (sound, key, value) with no row moves nothing PRISM has (OSC 1 PD AMOUNT, AMP PAN): the builders drop it.
struct LockMap {
    uint8_t sound, cathodeKey;
    int16_t cathodeValue;
    uint8_t prismKey;
    int16_t prismValue;
};

struct Sound {
    int16_t trim;   // the translator's level match, tenths of a dB: added to the lane's COLOUR LEVEL
    int16_t v[engines::prism::kParams];
};

enum Id : uint8_t {
    NEW_L1,   // NEW L1 (was CATHODE SAW BP)
    NEW_L4,   // NEW L4 (was CATHODE SQR BP): grade CB, closest
    DEMO_SET_L7,   // DEMO SET L7 (was CATHODE SAW LADDER)
    DEMO_V0_L4,   // DEMO V0 L4 (was CATHODE SAW+SAW+7 LP)
    STRESS_L1,   // STRESS L1 (was CATHODE SIN LP)
    EXACT_L4,   // EXACT L4 (was CATHODE SAW BP): grade CB, closest
    kCount
};

inline constexpr Sound kSounds[kCount] = {
    {12, {0, 333, 0, 0, 0, 0, 600, 0, 431, 328, 1, 137, 22, 252, 0, 0, 2, 5, 94, 92, 398, 0, 2, 0, 0, 333, 0, 0, 0, 1, 1, 16, 441, 1000, 0, -1, 9500, 1, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},   // NEW_L1
    {11, {0, 667, 0, 0, 0, 0, 600, 0, 746, 328, 1, 80, 23, 252, 0, 0, 2, 5, 189, 482, 398, 0, 2, 0, 0, 333, 0, 0, 0, 1, 1, 16, 441, 1000, 0, -1, 9500, 1, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},   // NEW_L4
    {10, {0, 333, 0, 0, 0, 0, 600, 0, 374, 911, 3, 277, 132, 252, 0, 0, 2, 140, 157, 22, 398, 0, 2, 0, 0, 333, 0, 0, 0, 1, 1, 16, 441, 1000, 0, -1, 0, 1, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},   // DEMO_SET_L7
    {50, {0, 333, 0, 0, 0, 0, 600, 0, 574, 813, 0, 219, 105, 252, 0, 0, 2, 107, 236, 199, 398, 0, 2, 0, 960, 333, 71, 0, 0, 1, 1, 16, 441, 1000, 0, -1, 0, 1, 0, 0, -4, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},   // DEMO_V0_L4
    {30, {6, 0, 0, 0, 0, 0, 600, 0, 631, 813, 0, 219, 279, 252, 0, 0, 3, 324, 551, 199, 398, 0, 2, 0, 0, 333, 0, 0, 0, 1, 1, 16, 441, 1000, 0, -1, 0, 1, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},   // STRESS_L1
    {12, {0, 333, 0, 0, 0, 0, 600, 0, 560, 328, 1, 137, 22, 252, 0, 0, 2, 5, 94, 92, 398, 0, 2, 0, 0, 333, 0, 0, 0, 1, 1, 16, 441, 1000, 0, -1, 9500, 1, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},   // EXACT_L4
};

inline constexpr LockMap kLocks[] = {
    {NEW_L4, 25, 20, 8, 202},
    {NEW_L4, 25, 25, 8, 238},
    {NEW_L4, 25, 30, 8, 273},
    {NEW_L4, 25, 35, 8, 309},
    {NEW_L4, 25, 40, 8, 345},
    {NEW_L4, 25, 45, 8, 381},
    {NEW_L4, 25, 50, 8, 417},
    {NEW_L4, 25, 55, 8, 452},
    {DEMO_SET_L7, 25, 40, 8, 345},
    {DEMO_SET_L7, 25, 48, 8, 402},
    {DEMO_SET_L7, 25, 52, 8, 431},
    {DEMO_SET_L7, 25, 60, 8, 488},
    {DEMO_SET_L7, 25, 72, 8, 574},
    {DEMO_SET_L7, 25, 84, 8, 660},
    {DEMO_SET_L7, 25, 96, 8, 746},
    {STRESS_L1, 25, 40, 8, 345},
    {STRESS_L1, 25, 50, 8, 417},
    {STRESS_L1, 25, 60, 8, 488},
    {STRESS_L1, 25, 70, 8, 560},
    {STRESS_L1, 25, 90, 8, 703},
    {STRESS_L1, 25, 100, 8, 774},
    {STRESS_L1, 25, 100, 36, 9500},
    {STRESS_L1, 25, 110, 8, 846},
    {STRESS_L1, 25, 110, 36, 9500},
};

}  // namespace app::factory_prism

#endif
