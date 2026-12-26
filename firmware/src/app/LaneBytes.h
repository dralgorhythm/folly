// A lane head's stored values, one row each, in the order a project file holds them (app/ProjectFile.cpp writes and reads by this table, so the
// two cannot disagree) and with the range sanitize keeps them in (app/Model.cpp). A new lane knob is a member of LaneHead and a row at the END
// here: an older file has no byte for it and the lane keeps what a new lane has.
//
// A value under `lo` becomes `lo`; over `hi` it becomes `over`, which is `hi` for a quantity and the default for a choice from a list.
// kNoRange: sanitize leaves it to a rule of its own (fitHits for the Euclid pair; a phrase's id is any).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"

namespace app {

struct LaneByte {
    uint16_t at;      // offsetof(LaneHead, ...)
    uint8_t wide;     // bytes in the file and in memory: 1 or 2
    bool sign;        // an int8_t
    bool ranged;
    int16_t lo, hi, over;
};
constexpr LaneByte laneQuantity(size_t at, int lo, int hi, bool sign = false) { return {(uint16_t)at, 1, sign, true, (int16_t)lo, (int16_t)hi, (int16_t)hi}; }
constexpr LaneByte laneChoice(size_t at, int count, int fallback) { return {(uint16_t)at, 1, false, true, 0, (int16_t)(count - 1), (int16_t)fallback}; }
constexpr LaneByte laneFree(size_t at, int wide = 1) { return {(uint16_t)at, (uint8_t)wide, false, false, 0, 0, 0}; }

#define DBOY_LANE(m) offsetof(LaneHead, m)
constexpr LaneByte kLaneBytes[] = {
    laneChoice(DBOY_LANE(source), kSources, SRC_STEPS),
    laneQuantity(DBOY_LANE(world), 0, cap::kWorldSlots - 1),
    laneQuantity(DBOY_LANE(follow), 0, cap::kLanes - 1),   // (and never itself: sanitize)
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
    laneChoice(DBOY_LANE(pitch), kFollows, (int)Follow::Free),            // H02
    laneQuantity(DBOY_LANE(base), lim::kBase.lo, lim::kBase.hi, true),
    laneQuantity(DBOY_LANE(range), lim::kRange.lo, lim::kRange.hi),
    laneQuantity(DBOY_LANE(stray), lim::kStray.lo, lim::kStray.hi),
    laneQuantity(DBOY_LANE(unused), 0, 0),                                // (it was REACH)
    laneFree(DBOY_LANE(phrase), 2),                                       // F01
    laneQuantity(DBOY_LANE(rotate), 0, cap::kPhraseSteps - 1),
    laneFree(DBOY_LANE(rates)),                                           // (two choices in one byte: sanitize)
    laneQuantity(DBOY_LANE(lean), lim::kLean.lo, lim::kLean.hi, true),    // LEAN (an older file's lanes sit on the line)
    laneQuantity(DBOY_LANE(accent), lim::kAccent.lo, lim::kAccent.hi, true),   // LILT (an older file's lanes have none)
    laneQuantity(DBOY_LANE(lenAway), 0, cap::kMaxSteps),                  // (0: a file from before it)
    laneFree(DBOY_LANE(home)),                                            // where its notes were written (issue 1935, lens::homeOf; a file whose records end before it is refused: ProjectFile.cpp getGround)
    laneChoice(DBOY_LANE(over), 2, 0),                                    // (a file from before it says SRC_WORLD: sanitize)
    laneQuantity(DBOY_LANE(rests), 0, kThinAll),                          // THIN (0 in every older file)
};
#undef DBOY_LANE

// Every byte of a LaneHead is a row's: a member added without one does not compile.
// How long a lane's record is in a file that holds `member` (and so every row before it): a shorter one is from before that member.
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
