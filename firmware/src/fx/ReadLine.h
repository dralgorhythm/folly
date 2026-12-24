// Reading a delay line at a place that moves: what the shared DELAY and CHORUS and the lanes' own have in common.
#pragma once
#include <math.h>
#include <stdint.h>

#include "fx/FxUtil.h"

namespace fx {

// A read that lies `at` past a line's sample, 0 to 1, and falls back by s a sample: how many samples, at most `most`, until it lies between two others
inline int readRun(float at, float s, int most) {
    const float left = s > 0.0f ? at / s : s < 0.0f ? (at - 1.0f) / s : (float)most;
    const int k = left < (float)most ? (int)left + 1 : most;
    return k < most ? k : most;
}

// A block of a line's echoes: y[i], i under m, is what was written d + s * i samples before place w + i, between two of the line's samples.
// All of it must be written: d + s * i >= m. The ring is mask + 1 samples long, a power of two.
// At rest or on a slow wobble the read steps through the line one sample at a time, but for the odd one passed twice or passed over. The runs between
// those are plain copies with a mix that slides.
inline __attribute__((noinline)) void readLine16(const int16_t* ring, int mask, int w, float d, float s, float* y, int m) {
    int whole = (int)d + 1;   // the read starts this far back, and `at` past there
    float at = (float)whole - d;
    if (at >= 1.0f) { at -= 1.0f; --whole; }
    const int from = (w - whole) & mask;
    if (fabsf(s) < 1.0f / 8.0f && from + m + 8 <= mask) {   // count-ok: a wobble; and the samples it can pass over in a block
        const int16_t* p = ring + from;
        while (m > 0) {
            const int k = readRun(at, s, m);
            constexpr float unit = 1.0f / kStore16;
            const float fall = s * unit;
            float a = (float)*p, f = at * unit;
            for (int i = k / 2; i > 0; --i) {   // (two a pass, so none of the line's samples is moved between registers)
                const float b = (float)*++p;
                *y++ = a * unit + f * (b - a);
                a = (float)*++p;
                f -= fall;
                *y++ = b * unit + f * (a - b);
                f -= fall;
            }
            if (k & 1) *y++ = a * unit + f * ((float)*++p - a);
            at -= s * (float)k;
            if (at < 0.0f) { at += 1.0f; --p; }
            else if (at >= 1.0f) { at -= 1.0f; ++p; }
            m -= k;
        }
        return;
    }
    const float step = 1.0f - s;
    int back = 0;
    if (step < 0.0f) {   // (TIME turned up fast: the read runs backwards, so it is counted from its far end)
        back = (int)(-step * (float)m) + 1;
        at += (float)back;
    }
    for (int i = 0; i < m; ++i) {
        const float p = at + step * (float)i;
        const int k = (int)p;
        const float a = (float)ring[(from - back + k) & mask];
        y[i] = (a + (p - (float)k) * ((float)ring[(from - back + k + 1) & mask] - a)) * (1.0f / kStore16);
    }
}

}  // namespace fx
