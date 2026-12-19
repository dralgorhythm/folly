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

// r mapped onto 0..n-1 without division (Lemire). For a probability: below(r, 100) < percent.
constexpr uint32_t below(uint32_t r, uint32_t n) { return static_cast<uint32_t>((static_cast<uint64_t>(r) * n) >> 32); }

}  // namespace core
