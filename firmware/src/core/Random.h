// C1 randomness (contract §1): counter-based, no stream. A draw is a pure function of (seed, lane, tick, purpose), so a
// hit list is the same on host, WASM and board, after a seek, a re-trigger or any change to the order of draws.
// Integer-only: worlds may use it under `#pragma GCC poison float double`. The values are pinned by tests/core: changing
// the mixer changes every project's dice, so it never changes. A `purpose` value, once used, keeps its meaning.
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

// The k-th draw of one decision point, for a point that draws more than once at the same (lane, tick, purpose): an
// arpeggio's random order, the slices of one sync step. nth(r, 0) is r itself.
constexpr uint32_t nth(uint32_t r, uint32_t k) { return k ? mix32(r ^ k * 0x9e3779b9U) : r; }

// The purpose argument of rnd(): one name per use, so two decisions on the same lane and tick never share dice.
// Append only: one `constexpr uint8_t Name = N;` per line, N above every value before it, never reused (a draw keyed by
// a value is every project's dice). 0 is left for tests. tests/core/check_ids.py holds this list to main's.
namespace purpose {
constexpr uint8_t Probability = 1;   // a step's PROB (Sequencer)
constexpr uint8_t Arp         = 2;   // an arpeggio's RANDOM order (Theory.h arpSeq), the k-th note's draw is nth(.., k)
constexpr uint8_t SliceRandom = 3;   // a sampler step plays another slice (SLC RANDOM chance)
constexpr uint8_t SliceChoice = 4;   // which slice it plays then
constexpr uint8_t SliceRev    = 5;   // it plays the slice backwards (SLC RND REV chance)
constexpr uint8_t DriftLevel  = 6;   // a hit's DRIFT level offset (COLOUR, design L22; audio/EngineLanes)
constexpr uint8_t DriftPitch  = 7;   // its DRIFT pitch offset (NoteEvent::detune)
constexpr uint8_t DriftTone   = 8;   // its DRIFT tone offset (COLOUR's filter)
constexpr uint8_t Stray       = 9;   // a note lands one notch off the harmony (lane STRAY, design 14.2); nth(.., 1) picks up or down
constexpr uint8_t Wander      = 10;  // a progression slot plays its close relative instead (Ground WANDER, design 14.3); drawn on lane cap::kLanes
constexpr uint8_t DriftStart  = 11;  // a sampler hit's DRIFT start offset: how far into its region it begins (audio/Instrument driftHit)
constexpr uint8_t Scatter     = 12;  // how far off POSITION a struck or plucked hit lands (engines/Exciter.h landing)
}  // namespace purpose

// r mapped onto 0..n-1 without division (Lemire). For a probability: below(r, 100) < percent.
constexpr uint32_t below(uint32_t r, uint32_t n) { return static_cast<uint32_t>((static_cast<uint64_t>(r) * n) >> 32); }

}  // namespace core
