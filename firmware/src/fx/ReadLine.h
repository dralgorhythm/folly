// Reads a delay line at a moving place.
#pragma once
#include <math.h>
#include <stdint.h>

#include "fx/FxUtil.h"

namespace fx {

// A read lies `at` (0..1) past a line's sample and falls back by s a sample: how many samples, at most `most`, until it
// lies between two others
inline int readRun(float at, float s, int most) {
    const float left = s > 0.0f ? at / s : s < 0.0f ? (at - 1.0f) / s : (float)most;
    const int k = left < (float)most ? (int)left + 1 : most;
    return k < most ? k : most;
}

// y[i] is what was written d + s * i samples before place w + i, interpolated. All of it must be written: d + s * i >=
// m. The ring is mask + 1 samples, a power of two. On a slow wobble the read steps one sample at a time but for the odd
// one, so the runs between are plain copies with a sliding mix.
inline __attribute__((noinline)) void readLine16(const int16_t* ring, int mask, int w, float d, float s, float* y,
                                                 int m) {
    int whole = (int)d + 1;   // the read starts this far back, and `at` past there
    float at = (float)whole - d;
    if (at >= 1.0f) {
        at -= 1.0f;
        --whole;
    }
    const int from = (w - whole) & mask;
    if (fabsf(s) < 1.0f / 8.0f && from + m + 8 <= mask) {   // a wobble; and the samples it can pass over in a block
        const int16_t* p = ring + from;
        while (m > 0) {
            const int k = readRun(at, s, m);
            constexpr float unit = 1.0f / kStore16;
            const float fall = s * unit;
            float a = (float)*p, f = at * unit;
            for (int i = k / 2; i > 0; --i) {   // two a pass: no sample is moved between registers
                const float b = (float)*++p;
                *y++ = a * unit + f * (b - a);
                a = (float)*++p;
                f -= fall;
                *y++ = b * unit + f * (a - b);
                f -= fall;
            }
            if (k & 1) *y++ = a * unit + f * ((float)*++p - a);
            at -= s * (float)k;
            if (at < 0.0f) {
                at += 1.0f;
                --p;
            } else if (at >= 1.0f) {
                at -= 1.0f;
                ++p;
            }
            m -= k;
        }
        return;
    }
    const float step = 1.0f - s;
    int back = 0;
    if (step < 0.0f) {   // TIME turned up fast: the read runs backwards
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

}   // namespace fx
