// Where a descriptor's value (an engine's, COLOUR's: core/ParamDef.h) sits on its knob's travel, and where a turn takes it. Most travel evenly.
// A time or a frequency travels by ratio: even milliseconds put PRISM's ATTACK at 33 ms one detent after 2, and spent two thirds of DECAY's
// travel on lengths that sound alike (tests/app/knob_reach.cpp measures it). Only the hand and the drawn bar go through here: what is stored
// is the value, so no saved sound changes. A learned controller travels as the hand does.
// An amount mostly heard at one end travels by squares (core/ParamDef.h kLowFine, kHighFine; kLowCoarse by a gentler power): a layer's LEVEL did 21 dB in its first sixteenth and
// under 1 dB in each of its last eight.
// A knob whose value counts down (core::kDown) travels from its top to one over its bottom, which is OFF.
#pragma once
#include <math.h>

#include "core/ParamDef.h"

namespace app {

constexpr int kKnobTurn = 128;          // detents from end to end of a knob with more values than that
constexpr float kTravelRatio = 400.0f;  // the widest the ratio of the ends is taken as (a range from 0 has none): 5 ms to 8 s puts 0.4 s at the middle
constexpr float kShortRatio = 40.0f;    // the same for tenths of a millisecond and Hz from 0: under 1 ms, or 25 Hz, a step is not heard
constexpr int kDarkest = 100;           // Hz: the bottom of a low-pass that is OFF at the top (kOffAtTop); under it the sound is gone
constexpr float kCoarsePower = 0.7f;   // kLowCoarse: the first sixteenth of the turn is a seventh of the range
constexpr float kSliver = 0.5f / (float)kKnobTurn;   // less than half a detent from an end is the end: no last turn that hardly moves
constexpr float kLastOpen = 1.0f - 1.0f / (float)kKnobTurn;   // the brightest a kOffAtTop knob goes before OFF, one detent short of the end

inline bool byRatio(const core::ParamDef& d) {
    return d.show == core::Display::Ms || d.show == core::Display::TenthMs || d.show == core::Display::Hz || d.show == core::Display::CentiHz;
}
inline float travelRatio(const core::ParamDef& d) {
    if (d.flags & core::kOffAtTop) return (float)d.hi / (float)kDarkest;
    if (d.lo > 0 && (float)d.hi < kTravelRatio * (float)d.lo) return (float)d.hi / (float)d.lo;
    return d.lo == 0 && d.show != core::Display::Ms ? kShortRatio : kTravelRatio;
}
inline bool travelsEvenly(const core::ParamDef& d) { return !byRatio(d) && !(d.flags & core::kTravel); }
// Where a value stands between others: OFF is the most open a kOffAtTop knob gets, and the cleanest a kDown one does.
inline int travelRank(const core::ParamDef& d, int hi, int v) { return d.flags & (core::kOffAtTop | core::kDown) && v <= d.lo ? hi : v; }

// `hi`: the knob's top now (a SAMPLE knob's is the last sample there is). 0..1 from lo to hi.
inline float travelOf(const core::ParamDef& d, int hi, int v) {
    if (hi <= d.lo) return 0.0f;
    if (d.flags & core::kDown) return v <= d.lo ? 0.0f : (float)(hi - v) / (float)(hi - d.lo - 1);
    if (d.flags & core::kOffAtTop) return v <= 0 ? 1.0f : v <= kDarkest ? 0.0f : logf((float)v / (float)kDarkest) / logf(travelRatio(d)) * kLastOpen;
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
    if (d.flags & core::kOffAtTop) return at > kLastOpen + kSliver ? 0 : (int)((float)kDarkest * powf(travelRatio(d), at < kLastOpen ? at / kLastOpen : 1.0f) + 0.5f);
    if (d.flags & core::kLowFine) at *= at;
    else if (d.flags & core::kHighFine) at = 1.0f - (1.0f - at) * (1.0f - at);
    else if (d.flags & core::kLowCoarse) at = powf(at, kCoarsePower);
    else if (byRatio(d)) { const float r = travelRatio(d); at = (powf(r, at) - 1.0f) / (r - 1.0f); }
    return d.lo + (int)(at * (float)(hi - d.lo) + 0.5f);
}
// An amount as a picture shows it: as far along its range as the knob is along its turn, so every click moves it. A time or a frequency as it is:
// the scenes place those by ratio themselves.
inline int travelSeen(const core::ParamDef& d, int v) {
    return d.flags & (core::kLowFine | core::kHighFine | core::kLowCoarse) ? d.lo + (int)(travelOf(d, d.hi, v) * (float)(d.hi - d.lo) + 0.5f) : v;
}
// A turn of a knob that does not travel evenly: at least one value a detent, however short the time.
inline int travelStep(const core::ParamDef& d, int hi, int v, int detents) {
    if (d.flags & core::kDown) {
        const int n = (v <= d.lo ? hi : v) - detents * (1 + (hi - d.lo - 1) / kKnobTurn);
        return n > hi ? hi : n <= d.lo ? d.lo + 1 : n;
    }
    if (d.flags & core::kOffAtTop) return v > 0 && v <= kDarkest && detents < 0 ? v : travelAt(d, hi, travelOf(d, hi, v) + (float)detents / (float)kKnobTurn);
    const int to = travelAt(d, hi, travelOf(d, hi, v) + (float)detents / (float)kKnobTurn), least = v + detents;
    const int n = detents > 0 ? (to > least ? to : least) : (to < least ? to : least);
    const float left = travelOf(d, hi, n);
    return detents > 0 ? (n >= hi || left > 1.0f - kSliver ? hi : n) : (n <= d.lo || (left < kSliver && v - n > 1) ? d.lo : n);
}

}  // namespace app
