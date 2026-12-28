// Where a value (core/ParamDef.h) sits on its knob's travel. Most travel evenly; a time or a frequency by ratio; an
// amount heard mostly at one end by squares (kLowFine, kHighFine) or a gentler power (kLowCoarse). core::kDown travels
// from its top to one over its bottom, which is OFF. Only the hand, a learned controller and the drawn bar come through
// here: what is stored is the value.
#pragma once
#include <math.h>

#include "core/ParamDef.h"

namespace app {

constexpr int kKnobTurn = 128;   // detents end to end, for a knob with more values
constexpr float kTravelRatio = 400.0f;   // the widest ratio of the ends (a range from 0 has none)
// for tenths of a millisecond and Hz from 0: under 1 ms or 25 Hz a step is not heard
constexpr float kShortRatio = 40.0f;
constexpr int kDarkest = 100;   // Hz: a kOffAtTop low-pass's bottom; under it the sound is gone
constexpr float kCoarsePower = 0.7f;   // the first sixteenth of the turn is a seventh of the range
constexpr float kSliver = 0.5f / (float)kKnobTurn;   // less than half a detent from an end is the end
constexpr float kLastOpen = 1.0f - 1.0f / (float)kKnobTurn;   // the brightest a kOffAtTop knob goes before OFF

inline bool byRatio(const core::ParamDef& d) {
    return d.show == core::Display::Ms || d.show == core::Display::TenthMs || d.show == core::Display::Hz ||
        d.show == core::Display::CentiHz;
}
inline float travelRatio(const core::ParamDef& d) {
    if (d.flags & core::kOffAtTop) return (float)d.hi / (float)kDarkest;
    if (d.lo > 0 && (float)d.hi < kTravelRatio * (float)d.lo) return (float)d.hi / (float)d.lo;
    return d.lo == 0 && d.show != core::Display::Ms ? kShortRatio : kTravelRatio;
}
inline bool travelsEvenly(const core::ParamDef& d) { return !byRatio(d) && !(d.flags & core::kTravel); }
// OFF is the most open of a kOffAtTop knob, the cleanest of a kDown one.
inline int travelRank(const core::ParamDef& d, int hi, int v) {
    return d.flags & (core::kOffAtTop | core::kDown) && v <= d.lo ? hi : v;
}

// `hi`: the knob's top now. 0..1 from lo to hi.
inline float travelOf(const core::ParamDef& d, int hi, int v) {
    if (hi <= d.lo) return 0.0f;
    if (d.flags & core::kDown) return v <= d.lo ? 0.0f : (float)(hi - v) / (float)(hi - d.lo - 1);
    if (d.flags & core::kOffAtTop)
        return v <= 0       ? 1.0f
            : v <= kDarkest ? 0.0f
                            : logf((float)v / (float)kDarkest) / logf(travelRatio(d)) * kLastOpen;
    const float even = (float)(v - d.lo) / (float)(hi - d.lo);
    if (d.flags & core::kLowFine) return sqrtf(even < 0.0f ? 0.0f : even);
    if (d.flags & core::kHighFine) return 1.0f - sqrtf(even > 1.0f ? 0.0f : 1.0f - even);
    if (d.flags & core::kLowCoarse) return powf(even < 0.0f ? 0.0f : even, 1.0f / kCoarsePower);
    if (!byRatio(d)) return even;
    const float r = travelRatio(d);
    return logf(1.0f + (even < 0.0f ? 0.0f : even) * (r - 1.0f)) / logf(r);
}
inline int travelAt(const core::ParamDef& d, int hi, float at) {
    at = at < 0.0f ? 0.0f : at > 1.0f ? 1.0f : at;
    if (d.flags & core::kDown) return hi - (int)(at * (float)(hi - d.lo - 1) + 0.5f);
    if (d.flags & core::kOffAtTop)
        return at > kLastOpen + kSliver
            ? 0
            : (int)((float)kDarkest * powf(travelRatio(d), at < kLastOpen ? at / kLastOpen : 1.0f) + 0.5f);
    if (d.flags & core::kLowFine) at *= at;
    else if (d.flags & core::kHighFine) at = 1.0f - (1.0f - at) * (1.0f - at);
    else if (d.flags & core::kLowCoarse) at = powf(at, kCoarsePower);
    else if (byRatio(d)) {
        const float r = travelRatio(d);
        at = (powf(r, at) - 1.0f) / (r - 1.0f);
    }
    return d.lo + (int)(at * (float)(hi - d.lo) + 0.5f);
}
// As a picture shows it: an amount as far along as the knob; a time or a frequency as it is, the scenes place those by
// ratio.
inline int travelSeen(const core::ParamDef& d, int v) {
    return d.flags & (core::kLowFine | core::kHighFine | core::kLowCoarse)
        ? d.lo + (int)(travelOf(d, d.hi, v) * (float)(d.hi - d.lo) + 0.5f)
        : v;
}
// At least one value a detent, however short the time.
inline int travelStep(const core::ParamDef& d, int hi, int v, int detents) {
    if (d.flags & core::kDown) {
        const int n = (v <= d.lo ? hi : v) - detents * (1 + (hi - d.lo - 1) / kKnobTurn);
        return n > hi ? hi : n <= d.lo ? d.lo + 1 : n;
    }
    if (d.flags & core::kOffAtTop)
        return v > 0 && v <= kDarkest && detents < 0
            ? v
            : travelAt(d, hi, travelOf(d, hi, v) + (float)detents / (float)kKnobTurn);
    const int to = travelAt(d, hi, travelOf(d, hi, v) + (float)detents / (float)kKnobTurn), least = v + detents;
    const int n = detents > 0 ? (to > least ? to : least) : (to < least ? to : least);
    const float left = travelOf(d, hi, n);
    return detents > 0 ? (n >= hi || left > 1.0f - kSliver ? hi : n)
                       : (n <= d.lo || (left < kSliver && v - n > 1) ? d.lo : n);
}

}   // namespace app
