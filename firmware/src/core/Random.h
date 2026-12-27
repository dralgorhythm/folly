// C1 randomness: counter-based, no stream. A draw is a pure function of (seed, lane, tick, purpose), so hits are the same on every target and after a
// seek. Never change the mixer: it would change every project's dice. Integers only, for worlds that poison float and double.
#pragma once
#include <stdint.h>

#include "core/Tick.h"

namespace core {

// lowbias32 (C. Wellons' hash-prospector): a full-avalanche 32-bit integer mixer
constexpr uint32_t mix32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

constexpr uint32_t rnd(uint32_t seed, uint8_t lane, Tick tick, uint8_t purpose) {
    uint32_t h = mix32(seed ^ 0x9e3779b9U);
    h = mix32(h ^ tick);
    return mix32(h ^ (static_cast<uint32_t>(lane) << 8 | purpose));
}

// The k-th draw of one decision point that draws more than once. nth(r, 0) is r.
constexpr uint32_t nth(uint32_t r, uint32_t k) { return k ? mix32(r ^ k * 0x9e3779b9U) : r; }

// One name per use, so two decisions on the same lane and tick never share dice. Append only, never reused: `constexpr uint8_t Name = N;`, N above
// every value before it (tests/core/check_ids.py). 0 is for tests.
namespace purpose {
constexpr uint8_t Probability = 1;   // a step's PROB
constexpr uint8_t Arp         = 2;   // an arpeggio's RANDOM order; the k-th note's draw is nth(.., k)
constexpr uint8_t SliceRandom = 3;   // a sampler step plays another slice (SLC RANDOM)
constexpr uint8_t SliceChoice = 4;   // which slice
constexpr uint8_t SliceRev    = 5;   // it plays backwards (SLC RND REV)
constexpr uint8_t DriftLevel  = 6;   // a hit's DRIFT level offset
constexpr uint8_t DriftPitch  = 7;   // its pitch offset (NoteEvent::detune)
constexpr uint8_t DriftTone   = 8;   // its tone offset (COLOUR's filter)
constexpr uint8_t Stray       = 9;   // a note lands one notch off the harmony; nth(.., 1) picks up or down
constexpr uint8_t Wander      = 10;  // a progression slot plays its close relative (Ground WANDER); drawn on lane cap::kLanes
constexpr uint8_t DriftStart  = 11;  // how far into its region a sampler hit begins
constexpr uint8_t Scatter     = 12;  // how far off POSITION a struck or plucked hit lands
}  // namespace purpose

// r mapped onto 0..n-1 without division (Lemire). A probability: below(r, 100) < percent.
constexpr uint32_t below(uint32_t r, uint32_t n) { return static_cast<uint32_t>((static_cast<uint64_t>(r) * n) >> 32); }

}  // namespace core
