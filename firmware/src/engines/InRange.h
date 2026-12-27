#ifndef __ENGINES_INRANGE_H
#define __ENGINES_INRANGE_H

#include <stdint.h>

#include "core/Capacity.h"
#include "engines/Engine.h"

// No engine is given a value its knob cannot hold. An engine's compile() trusts its values: a table is read by one, a loop runs until one is
// reached. The song's reader brings every value into its knob's range (app/Model.cpp, sanitizeValues), and so does each knob. What neither sees is
// a write the audio interrupt got into: the panel reads a knob's range and writes its value, and between the two a kit lands and the lane has another
// engine. The value is then one that engine's knob never had (MODAL's BEND at STRING's 8000 ran a search of sixteen million turns inside a
// block). Whoever compiles a sound asks here first, so that the engines need not each be proven against every number.
namespace engines {

// The most a knob's value may be: its range's top, but for the knob that makes one voice a chord, where a step's own chord is a value the knob
// has not got (ChordKnob: all of them under the bits of `whole`, and the row answers for each).
inline int topOf(const EngineDesc& d, int i) {
    return d.chord.forStep && i == d.chord.param ? (int)(8 * sizeof d.chord.whole) - 1 : d.params[i].hi;   // count-ok: bits in a byte
}

// `v`, when every value of `d`'s is inside its range, as all are but after such a write or on a step that is a chord; else `fixed`, with those brought
// to the nearer end. For values nothing writes meanwhile: the interrupt's own copy, or one the caller made. (Not inline, here and below: what the
// interrupt compiles from is asked in a file of its own, so that the lanes' code is laid out as it was.)
const int16_t* inRange(const EngineDesc& d, const int16_t* v, int16_t fixed[cap::kSoundParams]);

// The same for `v` that is `base` with a few values laid over (a note's own, on its step), when `base` is known to be inside its ranges: only
// the values that differ are looked at, two at a time. A step's own chord is let through here, so a chord costs no copy.
const int16_t* inRangeOver(const EngineDesc& d, const int16_t* base, const int16_t* v, int16_t fixed[cap::kSoundParams]);

// The same for values the interrupt may write while they are read (the song itself, from the main loop): each is read once, into `out`.
inline void inRangeCopy(const EngineDesc& d, const int16_t* v, int16_t out[cap::kSoundParams]) {
    for (int i = 0; i < d.nParams; ++i) {
        const int lo = d.params[i].lo, hi = topOf(d, i), x = v[i];
        out[i] = (int16_t)(x < lo ? lo : x > hi ? hi : x);
    }
}

}  // namespace engines

#endif
