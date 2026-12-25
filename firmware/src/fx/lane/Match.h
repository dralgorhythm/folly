#pragma once
#include <math.h>

namespace fx {
namespace lane {

// Keeps an effect about as loud as what came in, whatever its knobs do to the level: the power of both over a third of a second, and a gain that follows as slowly, so a hit
// keeps its shape. The effect adds what it took and what it made (before `gain`) as it goes, one sample in four, and calls step() once a block.
struct Match {
    float in, out, gain, took, made;
    void start() { gain = 1.0f; }
    void hear(float x, float y) { took += x * x; made += y * y; }
    void step(int n, float least = 0.0f) {   // glide from the old gain to the new over the next block. `least`: under that part of `in` a tail is no news, and the gain stands
        const float k = (float)n * 6.5e-5f, now = took * 4.0f / (float)n;
        in += k * (now - in);
        out += k * (made * 4.0f / (float)n - out);
        took = made = 0.0f;
        if (in < 1e-6f || now < least * in) return;   // (quiet: what the next hit gets is what the last one had)
        const float to = sqrtf(in / (out + 1e-7f));
        gain += k * (fmaxf(0.3f, fminf(to, 2.5f)) - gain);   // count-ok: -10 to +8 dB
    }
};

}  // namespace lane
}  // namespace fx
