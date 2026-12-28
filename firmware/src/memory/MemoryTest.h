#ifndef __MEMORY_TEST_H
#define __MEMORY_TEST_H

#include <stddef.h>
#include <stdint.h>

// A march over a memory: write, then up the addresses reading each word and writing its inverse, down again reading
// that and writing the first back, and one last read. Every bit is read as 0 and as 1, reads and writes alternate on
// the bus, and a cell that disturbs a neighbour, or a dead address line, is found whichever way round it works.
namespace memory {

struct TestResult {
    uint32_t errors = 0;   // words that read back wrong
    uint32_t badBits = 0;   // every bit that was ever wrong
    uint32_t first = 0;   // the first wrong word's index
};

// each word its own address; no order at all; neighbouring words opposite, so all lines switch at once
enum class Pattern : uint8_t { Address, Noise, Stripes };
constexpr Pattern kPatterns[] = {Pattern::Address, Pattern::Noise, Pattern::Stripes};

inline uint32_t patternAt(Pattern p, uint32_t i) {
    switch (p) {
        case Pattern::Address: return i;
        case Pattern::Noise: {
            uint32_t x = i * 2654435761u;
            x ^= x >> 15;
            x *= 2246822519u;
            return x ^ x >> 13;
        }
        case Pattern::Stripes: break;
    }
    return i & 1u ? 0xAAAAAAAAu : 0x55555555u;
}

// `step(k)` is called every `kChunk` words, and once between the passes with k = 0: the board must flush its cache
// then, and keep its watchdog quiet.
constexpr uint32_t kChunk = 1u << 18;
template <class Step>
void march(volatile uint32_t* m, uint32_t words, Pattern p, TestResult& r, Step step) {
    const auto check = [&](uint32_t i, uint32_t want) {
        const uint32_t bad = m[i] ^ want;
        if (!bad) return;
        if (!r.errors++) r.first = i;
        r.badBits |= bad;
    };
    const auto each = [&](uint32_t n) {
        if (!(n % kChunk) && n) step(n);
    };
    for (uint32_t i = 0; i < words; ++i) {
        each(i);
        m[i] = patternAt(p, i);
    }
    step(0);
    for (uint32_t i = 0; i < words; ++i) {
        each(i);
        const uint32_t w = patternAt(p, i);
        check(i, w);
        m[i] = ~w;
    }
    step(0);
    for (uint32_t i = words; i-- > 0;) {
        each(i);
        const uint32_t w = patternAt(p, i);
        check(i, ~w);
        m[i] = w;
    }
    step(0);
    for (uint32_t i = 0; i < words; ++i) {
        each(i);
        check(i, patternAt(p, i));
    }
    step(0);
}

}   // namespace memory

#endif
