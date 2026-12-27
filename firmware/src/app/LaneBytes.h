// A lane head's stored values, a row each, in the project file's order (app/ProjectFile.cpp reads and writes by it), with sanitize's range. A new lane knob is a
// member of LaneHead and a row at the END: an older file has no byte for it, and the lane keeps a new lane's value.
// Under `lo` becomes `lo`; over `hi` becomes `over`: `hi` for a quantity, the default for a choice. laneFree: sanitize has a rule of its own.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"

namespace app {

struct LaneByte {
    uint16_t at;
    uint8_t wide;     // bytes, in the file and in memory
    bool sign;
    bool ranged;
    int16_t lo, hi, over;
};
constexpr LaneByte laneQuantity(size_t at, int lo, int hi, bool sign = false) { return {(uint16_t)at, 1, sign, true, (int16_t)lo, (int16_t)hi, (int16_t)hi}; }
constexpr LaneByte laneChoice(size_t at, int count, int fallback) { return {(uint16_t)at, 1, false, true, 0, (int16_t)(count - 1), (int16_t)fallback}; }
constexpr LaneByte laneFree(size_t at, int wide = 1) { return {(uint16_t)at, (uint8_t)wide, false, false, 0, 0, 0}; }

#define DBOY_LANE(m) offsetof(LaneHead, m)
constexpr LaneByte kLaneBytes[] = {
    laneChoice(DBOY_LANE(under), kSources, SRC_STEPS),
    laneQuantity(DBOY_LANE(world), 0, cap::kWorldSlots - 1),
    laneQuantity(DBOY_LANE(follow), 0, cap::kLanes - 1),   // never itself: sanitize
    laneQuantity(DBOY_LANE(channel), 0, cap::kWorldChannels - 1),
    laneChoice(DBOY_LANE(combine), kCombines, COMB_WORLD),
    laneChoice(DBOY_LANE(energy), kEnergyResponses, ER_BOTH),
    laneQuantity(DBOY_LANE(len), 1, cap::kMaxSteps),
    laneFree(DBOY_LANE(euK)),
    laneFree(DBOY_LANE(euR)),
    laneQuantity(DBOY_LANE(root), lim::kRoot.lo, lim::kRoot.hi),
    laneQuantity(DBOY_LANE(gate), lim::kGate.lo, lim::kGate.hi),
    laneQuantity(DBOY_LANE(arp.mode), 0, kArpModeCount - 1),
    laneQuantity(DBOY_LANE(arp.rate), 0, kArpRateCount - 1),
    laneQuantity(DBOY_LANE(arp.oct), lim::kArpOct.lo, lim::kArpOct.hi),
    laneQuantity(DBOY_LANE(arp.gate), lim::kArpGate.lo, lim::kArpGate.hi),
    laneChoice(DBOY_LANE(pitch), kFollows, (int)Follow::Free),
    laneQuantity(DBOY_LANE(base), lim::kBase.lo, lim::kBase.hi, true),
    laneQuantity(DBOY_LANE(range), lim::kRange.lo, lim::kRange.hi),
    laneQuantity(DBOY_LANE(stray), lim::kStray.lo, lim::kStray.hi),
    laneQuantity(DBOY_LANE(unused), 0, 0),                                // REACH in older files
    laneFree(DBOY_LANE(phrase), 2),
    laneQuantity(DBOY_LANE(rotate), 0, cap::kPhraseSteps - 1),
    laneFree(DBOY_LANE(rates)),                                           // two choices in one byte: sanitize
    laneQuantity(DBOY_LANE(lean), lim::kLean.lo, lim::kLean.hi, true),
    laneQuantity(DBOY_LANE(accent), lim::kAccent.lo, lim::kAccent.hi, true),   // LILT
    laneQuantity(DBOY_LANE(lenAway), 0, cap::kMaxSteps),                  // 0: a file from before it
    laneFree(DBOY_LANE(home)),                                            // where its notes were written (lens::homeOf); a file whose records end before it is refused (getGround)
    laneChoice(DBOY_LANE(over), 2, 0),                                    // an older file says SRC_WORLD: sanitize
    laneQuantity(DBOY_LANE(rests), 0, kThinAll),
};
#undef DBOY_LANE

// A lane's record length in a file that holds the member at `at`: a shorter one is from before it.
constexpr size_t laneBytesThrough(size_t at) { size_t n = 0; for (const LaneByte& b : kLaneBytes) { n += b.wide; if (b.at == at) return n; } return 0; }
constexpr size_t laneBytesHeld() { size_t n = 0; for (const LaneByte& b : kLaneBytes) n += b.wide; return n; }
static_assert(laneBytesHeld() == sizeof(LaneHead), "a LaneHead member needs its row in kLaneBytes (at the end: files are read in this order)");

inline int laneByteGet(const LaneHead& h, const LaneByte& b) {
    const uint8_t* p = (const uint8_t*)&h + b.at;
    if (b.wide == 2) { uint16_t v; __builtin_memcpy(&v, p, 2); return v; }
    return b.sign ? (int)(int8_t)*p : (int)*p;
}
inline void laneByteSet(LaneHead& h, const LaneByte& b, int v) {
    uint8_t* p = (uint8_t*)&h + b.at;
    if (b.wide == 2) { const uint16_t w = (uint16_t)v; __builtin_memcpy(p, &w, 2); }
    else *p = (uint8_t)v;
}

}  // namespace app
