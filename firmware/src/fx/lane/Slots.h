#ifndef __FX_LANE_SLOTS_H
#define __FX_LANE_SLOTS_H

// A lane's effects as a song stores them (app::Sound::slots) and as the lane plays them (fx/lane/LaneFx.h). No sound code here: the model includes it.
//
// All zeros is "no effects, in the order 1 2 3", so a cleared sound is a right one. An effect stays in its record for as long as the lane holds it
// and the order is a value beside the records: its step locks, its movers and UNDO follow it when it changes place.
#include <stdint.h>

#include "core/Id.h"
#include "core/capacity/LaneFx.h"

namespace fx {
namespace lane {

using core::UnitId;

struct Record { UnitId effect; int16_t v[cap::kFxValues]; };   // kNoUnit: empty. An id this build lacks is kept as it is, and silent

// Every order three records can stand in, by the number that is stored. Append only.
constexpr uint8_t kOrders[][cap::kLaneFx] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};   // count-ok: the six
constexpr uint8_t kOrderCount = sizeof(kOrders) / sizeof(kOrders[0]);

// These give both sides the same when both come in the same, so a mono lane stays one: its WIDTH has nothing to spread (tests/fx/lane_fx.cpp holds the list).
constexpr bool keepsMono(UnitId e) {
    namespace u = core::unit;
    return e == core::kNoUnit || e == u::LaneCrush || e == u::LaneAmp || e == u::LaneStutter || e == u::LaneBadLine || e == u::LaneCrease;
}

struct Settings {
    Record rec[cap::kLaneFx];
    uint8_t order;   // kOrders' row
    uint8_t spare[3];   // count-ok: 0, up to a whole word

    const uint8_t* places() const { return kOrders[order < kOrderCount ? order : 0]; }   // the record in each place, first to last
    // The effects in two places change them.
    void swap(int a, int b) {
        const uint8_t* now = places();
        for (uint8_t k = 0; k < kOrderCount; ++k) {
            bool is = true;
            for (int i = 0; i < cap::kLaneFx; ++i) is = is && kOrders[k][i] == now[i == a ? b : i == b ? a : i];
            if (is) { order = k; return; }
        }
    }
    bool any() const { for (const Record& r : rec) if (r.effect != core::kNoUnit) return true; return false; }
};
static_assert(sizeof(Settings) % 4 == 0, "whole words, as the sound it is part of");

}  // namespace lane
}  // namespace fx

#endif
