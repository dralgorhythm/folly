#include "engines/InRange.h"

namespace engines {

const int16_t* inRange(const EngineDesc& d, const int16_t* v, int16_t fixed[cap::kSoundParams]) {
    int in = 0;   // (its sign: a value under its range or over it)
    for (int i = 0; i < d.nParams; ++i) in |= (v[i] - d.params[i].lo) | (d.params[i].hi - v[i]);
    if (__builtin_expect(in >= 0, 1)) return v;
    for (int i = 0; i < d.nParams; ++i) {
        const int lo = d.params[i].lo, hi = topOf(d, i);
        fixed[i] = (int16_t)(v[i] < lo ? lo : v[i] > hi ? hi : v[i]);
    }
    return fixed;
}

const int16_t* inRangeOver(const EngineDesc& d, const int16_t* base, const int16_t* v, int16_t fixed[cap::kSoundParams]) {
    const auto outside = [&](int i) { return v[i] != base[i] && (v[i] < d.params[i].lo || v[i] > topOf(d, i)); };
    bool out = false;
    int i = 0;
    for (; i + 1 < d.nParams; i += 2) {
        uint32_t a, b;   // (two values a word)
        __builtin_memcpy(&a, v + i, sizeof a);
        __builtin_memcpy(&b, base + i, sizeof b);
        if (__builtin_expect(a != b, 0)) out |= outside(i) || outside(i + 1);
    }
    if (i < d.nParams) out |= outside(i);
    if (__builtin_expect(!out, 1)) return v;
    return inRange(d, v, fixed);
}

}  // namespace engines
