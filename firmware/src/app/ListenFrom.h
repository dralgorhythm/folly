#pragma once
// MOD's SOURCE knob after its waves (U05 #160, design L8): the readings a mover can follow (app/Mover.h) as one list a knob walks, and back. Only the stored id is
// saved, never the place in this list, so more slots or readings may move the later entries.
//
//   0              OFF
//   1 ..           world slot A's readings, then slot B's and on (cap::kWorldSlots x cap::kReadings)
//   then           world zero's readings: bar position, beat pulse, Energy (cap::kReadings)
//   then           hit velocity, hit value; a keyboard's mod wheel and its touch (pressure)
//   then           each lane's hits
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
constexpr int kListenFroms = kListenLaneFrom + cap::kLanes;   // entries on the FROM knob

static_assert(MSRC_VALUE == MSRC_VEL + 1 && MSRC_WHEEL == MSRC_VALUE + 1 && MSRC_TOUCH == MSRC_WHEEL + 1 && MSRC_LANE == MSRC_TOUCH + 1, "listenSource counts through them");
constexpr uint8_t listenSource(int f) {   // FROM entry `f`, clamped to the list
    f = f < 0 ? 0 : f >= kListenFroms ? kListenFroms - 1 : f;
    if (f == 0) return MSRC_OFF;
    if (f < kListenZeroFrom) return moverWorld((f - kListenWorldFrom) / cap::kReadings, (f - kListenWorldFrom) % cap::kReadings);
    if (f < kListenVelFrom) return (uint8_t)(MSRC_ZERO + f - kListenZeroFrom);
    return (uint8_t)(MSRC_VEL + f - kListenVelFrom);   // (and on through the lanes)
}
constexpr int listenFrom(uint8_t source) {   // 0 for a source the list has not
    for (int f = 1; f < kListenFroms; ++f) if (listenSource(f) == source) return f;
    return 0;
}

// The FOLLOW a point that allows `modes` (engines::ListenMode bits, not none) plays, asked for `chosen`.
constexpr int moverFollow(int chosen, uint8_t modes) {
    if (chosen < kMoverFollows && (modes >> chosen & 1)) return chosen;
    if (modes & engines::kPerHit) return MFOL_PER_HIT;
    return modes & engines::kSmooth ? MFOL_SMOOTH : MFOL_PER_BAR;
}

}  // namespace app
