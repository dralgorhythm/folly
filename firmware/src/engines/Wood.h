// A wooden body for an engine's sound to stand in (BOW's, and STRING's box): one bump of the wood, and its top. Set at compile time only.
#pragma once
#include "core/Cold.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace wood {

struct Biquad { float b0, b1, b2, a1, a2; };
struct Wood {
    Biquad bump;
    float topK;   // the top: a one-pole
};

// A bump of db round hz.
DBOY_COLD inline Biquad bumpAt(float hz, float q, float db, float invSr) {
    const float a = lean::fastExp2(db * (0.5f / 6.0206f)), p = hz * invSr;
    const float al = lean::fastSinCycles(p) / (2.0f * q), k = -2.0f * lean::fastSinCycles(p + 0.25f), n = 1.0f / (1.0f + al / a);
    return {(1.0f + al * a) * n, k * n, (1.0f - al * a) * n, k * n, (1.0f - al / a) * n};
}

// amount 0..1: how much of it; size 0..1: a violin to a double bass.
DBOY_COLD inline Wood of(float amount, float size, float invSr) {
    return {bumpAt(230.0f * lean::fastExp2(0.15f - 1.6f * size), 2.0f, 9.0f * amount, invSr),
            1.0f - lean::fastExp2(-9.0647f * lean::fclamp(16000.0f * lean::fastExp2(-2.2f * amount) * invSr, 0.0f, 0.45f))};   // 2 pi / ln 2
}

}  // namespace wood
}  // namespace engines
