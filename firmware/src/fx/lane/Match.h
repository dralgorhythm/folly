#pragma once
#include <math.h>

namespace fx {
namespace lane {

// Keeps an effect about as loud as what came in, over a third of a second, so a hit keeps its shape. Call hear() for
// one sample in four, with what it took and what it made before `gain`, and step() once a block.
struct Match {
    float in, out, gain, took, made;
    void start() { gain = 1.0f; }
    void hear(float x, float y) {
        took += x * x;
        made += y * y;
    }
    void step(int n, float least = 0.0f) {   // `least`: under this part of `in` (a tail) the gain stands
        const float k = (float)n * 6.5e-5f, now = took * 4.0f / (float)n;
        in += k * (now - in);
        out += k * (made * 4.0f / (float)n - out);
        took = made = 0.0f;
        if (in < 1e-6f || now < least * in) return;   // quiet: the next hit gets the last one's gain
        const float to = sqrtf(in / (out + 1e-7f));
        gain += k * (fmaxf(0.3f, fminf(to, 2.5f)) - gain);   // -10 to +8 dB
    }
};

}   // namespace lane
}   // namespace fx
