#pragma once
#include <math.h>
#include <stdint.h>

namespace gfx {

// How loud a bar was, a column after the other: the icing on the bakery's cake (gfx/scenes/Bakery.h).
struct Icing {
    static constexpr int kStep = 18, kCols = 16 * kStep;   // columns a step
    static constexpr uint8_t kFull = 254, kTooLoud = 255;
    static constexpr float kTooLoudPeak = 0.8414f;   // -1.5 dB
    uint8_t h[kCols];   // 0 to kFull, as level() has it; kTooLoud: within 1.5 dB of clipping

    // of a peak: the most room where sounds are, and a soft one is still seen
    static float level(float peak) { return peak < 0.004f ? 0.0f : peak < 1.0f ? exp2f(0.75f * log2f(peak)) : 1.0f; }
    static uint8_t of(float peak) {
        return peak > kTooLoudPeak ? kTooLoud : (uint8_t)(level(peak) * (float)kFull + 0.5f);
    }
    int most() const {
        int m = 0;
        for (uint8_t v : h) m = v > m ? v : m;
        return m;
    }
    // A sound begins in column c, by its rise over the two before
    bool begins(int c) const {
        constexpr int kRise = 24;
        const int a = c > 0 ? h[c - 1] : 0, b = c > 1 ? h[c - 2] : 0;
        return h[c] > (a > b ? a : b) + kRise;
    }
};

// A peak that lets go slowly, or the waves of a low note would show one by one.
struct Held {
    float peak = 0.0f;
    float take(float x, float ms) {
        constexpr float kLetsGo = 1.0f / 25.0f;
        const float left = peak * fmaxf(0.0f, 1.0f - ms * kLetsGo);
        return peak = x > left ? x : left;
    }
};

}   // namespace gfx
