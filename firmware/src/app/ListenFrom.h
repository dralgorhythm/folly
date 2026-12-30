#pragma once
// The readings a mover can follow (app/Mover.h) as one list, for MOD's SOURCE knob. Store only the id, never the place
// here: more slots or readings move later entries. Order: OFF; each world slot's; world zero's (bar position, beat
// pulse, Energy); hit velocity and value; mod wheel and pressure; each lane's hits; each lane's loudness.
#include "app/Mover.h"
#include "core/Capacity.h"
#include "engines/Engine.h"

namespace app {

constexpr int kListenWorldFrom = 1;
constexpr int kListenZeroFrom = kListenWorldFrom + cap::kWorldSlots * cap::kReadings;
constexpr int kListenVelFrom = kListenZeroFrom + cap::kReadings;
constexpr int kListenValueFrom = kListenVelFrom + 1;
constexpr int kListenWheelFrom = kListenValueFrom + 1;
constexpr int kListenTouchFrom = kListenWheelFrom + 1;
constexpr int kListenLaneFrom = kListenTouchFrom + 1;
constexpr int kListenLoudFrom = kListenLaneFrom + cap::kLanes;
constexpr int kListenFroms = kListenLoudFrom + cap::kLanes;

static_assert(MSRC_VALUE == MSRC_VEL + 1 && MSRC_WHEEL == MSRC_VALUE + 1 && MSRC_TOUCH == MSRC_WHEEL + 1 &&
                  MSRC_LANE == MSRC_TOUCH + 1,
              "listenSource counts through them");
constexpr uint8_t listenSource(int f) {   // clamped to the list
    f = f < 0 ? 0 : f >= kListenFroms ? kListenFroms - 1 : f;
    if (f == 0) return MSRC_OFF;
    if (f < kListenZeroFrom)
        return moverWorld((f - kListenWorldFrom) / cap::kReadings, (f - kListenWorldFrom) % cap::kReadings);
    if (f < kListenVelFrom) return (uint8_t)(MSRC_ZERO + f - kListenZeroFrom);
    if (f >= kListenLoudFrom) return (uint8_t)(MSRC_LOUD + f - kListenLoudFrom);
    return (uint8_t)(MSRC_VEL + f - kListenVelFrom);
}
constexpr int listenFrom(uint8_t source) {   // 0: not on the list
    for (int f = 1; f < kListenFroms; ++f)
        if (listenSource(f) == source) return f;
    return 0;
}

// `modes`: engines::ListenMode bits, never none.
constexpr int moverFollow(int chosen, uint8_t modes) {
    if (chosen < kMoverFollows && (modes >> chosen & 1)) return chosen;
    if (modes & engines::kPerHit) return MFOL_PER_HIT;
    return modes & engines::kSmooth ? MFOL_SMOOTH : MFOL_PER_BAR;
}

}   // namespace app
