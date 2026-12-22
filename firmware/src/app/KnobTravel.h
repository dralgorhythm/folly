// Where a descriptor's value (an engine's, COLOUR's: core/ParamDef.h) sits on its knob's travel, and where a turn takes it. Most travel evenly.
// A time or a frequency travels by ratio: even milliseconds put PRISM's ATTACK at 33 ms one detent after 2, and spent two thirds of DECAY's
// travel on lengths that sound alike (tests/app/knob_reach.cpp measures it). Only the hand and the drawn bar go through here: what is stored
// is the value, so no saved sound changes. A knob whose value counts down (core::kDown) travels from its top to one over its bottom, which is OFF.
#pragma once
#include <math.h>

#include "core/ParamDef.h"

namespace app {

constexpr int kKnobTurn = 128;          // detents from end to end of a knob with more values than that
constexpr float kTravelRatio = 400.0f;  // the widest the ratio of the ends is taken as (a range from 0 has none): 5 ms to 8 s puts 0.4 s at the middle

inline bool byRatio(const core::ParamDef& d) {
    return d.show == core::Display::Ms || d.show == core::Display::TenthMs || d.show == core::Display::Hz || d.show == core::Display::CentiHz;
}
inline float travelRatio(const core::ParamDef& d) { return d.lo > 0 && (float)d.hi < kTravelRatio * (float)d.lo ? (float)d.hi / (float)d.lo : kTravelRatio; }

// `hi`: the knob's top now (a SAMPLE knob's is the last sample there is). 0..1 from lo to hi.
inline float travelOf(const core::ParamDef& d, int hi, int v) {
    if (hi <= d.lo) return 0.0f;
    if (d.flags & core::kDown) return v <= d.lo ? 0.0f : (float)(hi - v) / (float)(hi - d.lo - 1);
    const float even = (float)(v - d.lo) / (float)(hi - d.lo);
    if (!byRatio(d)) return even;
    const float r = travelRatio(d);
    return logf(1.0f + (even < 0.0f ? 0.0f : even) * (r - 1.0f)) / logf(r);
}
inline int travelAt(const core::ParamDef& d, int hi, float at) {
    at = at < 0.0f ? 0.0f : at > 1.0f ? 1.0f : at;
    if (byRatio(d)) { const float r = travelRatio(d); at = (powf(r, at) - 1.0f) / (r - 1.0f); }
    return d.lo + (int)(at * (float)(hi - d.lo) + 0.5f);
}
// A turn of a knob that travels by ratio: at least one value a detent, however short the time.
inline int travelStep(const core::ParamDef& d, int hi, int v, int detents) {
    const int to = travelAt(d, hi, travelOf(d, hi, v) + (float)detents / (float)kKnobTurn), least = v + detents;
    const int n = detents > 0 ? (to > least ? to : least) : (to < least ? to : least);
    const float left = travelOf(d, hi, n);
    constexpr float kSliver = 0.5f / (float)kKnobTurn;   // less than half a detent from an end is the end: no last turn that hardly moves
    return detents > 0 ? (n >= hi || left > 1.0f - kSliver ? hi : n) : (n <= d.lo || (left < kSliver && v - n > 1) ? d.lo : n);
}

}  // namespace app
