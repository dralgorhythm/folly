#ifndef __FX_UTIL_H
#define __FX_UTIL_H

#include <math.h>
#include <stdint.h>

#include <vector>

#include "core/Scaled.h"

// Every level a knob or a lock can move goes through a Smooth or a Ramp: a step would click.
namespace fx {

inline float dbToLin(float db) { return powf(10.0f, db * 0.05f); }

// One-pole smoother, per sample. `ms`: to cover 63% of a step.
struct Smooth {
    float cur = 0.0f, tgt = 0.0f, coef = 0.01f;
    void setTime(float ms, float sr) { coef = 1.0f - expf(-1.0f / (ms * 0.001f * sr)); }
    void snap(float v) { cur = tgt = v; }
    void set(float v) { tgt = v; }
    float next() {
        cur += coef * (tgt - cur);
        return cur;
    }
    bool settled() const { return fabsf(tgt - cur) < 1e-5f; }
    // next() would leave cur as it is for good, so a loop may read cur once. Asks next() itself, to round the same way.
    bool held() const {
        Smooth t = *this;
        return t.next() == cur;
    }
};

// Smooth stepped once a control block: advance(n) moves the exact one-pole n samples, and the block reads the straight
// line at(i)
struct Ramp {
    float cur = 0.0f, tgt = 0.0f;
    float from = 0.0f, step = 0.0f;   // the last advance()'s line
    void setTime(float ms, float sr, float land = 1e-5f) {   // land: this near the target it snaps
        perSample_ = 1.0f / (ms * 0.001f * sr);
        land_ = land;
        lastN_ = 0;
    }
    void snap(float v) {
        cur = tgt = from = v;
        step = 0.0f;
    }
    void set(float v) { tgt = v; }
    void jump(float v) {   // the target is kept
        cur = from = v;
        step = 0.0f;
    }
    bool held() const { return cur == tgt; }
    // returns the block's last value
    float advance(int n) {
        from = cur;
        if (cur == tgt) {
            step = 0.0f;
            return cur;
        }
        if (n != lastN_) {
            lastN_ = n;
            kN_ = 1.0f - expf(-(float)n * perSample_);
        }
        const float d = tgt - cur;
        cur = cur + kN_ * d;
        if (fabsf(tgt - cur) < land_) cur = tgt;
        step = (cur - from) / (float)n;
        return cur;
    }
    float at(int i) const { return from + step * (float)(i + 1); }

   private:
    float perSample_ = 0.01f, kN_ = 0.0f, land_ = 1e-5f;
    int lastN_ = 0;
};

// int16 rings: +-4.0 full scale, 12 dB over the mix's for a feedback loop's swell. Rounded, because truncation pulls
// every pass of a loop toward zero.
constexpr int kStoreBits = 13;
constexpr float kStore16 = (float)(1 << kStoreBits);
inline int16_t store16(float x) { return core::to16(core::nearest(x * kStore16)); }
// Cut toward zero, for a lane's own line: rounded, a loop at FEEDBACK 60% and up holds its last steps for good and the
// effect never sleeps.
inline int16_t cut16(float x) { return core::to16(core::fixed<kStoreBits>(x)); }
inline float load16(int16_t v) { return core::scaled<kStoreBits>((int32_t)v); }

// tape: an odd cubic, flat at +-1.5 in, +-1 out, slope 1 at 0
inline float sat(float x) {
    x = fminf(fmaxf(x, -1.5f), 1.5f);
    return x - 0.14814815f * x * x * x;
}

inline float onePole(float hz, float sr) { return 1.0f - expf(-6.2831853f * hz / sr); }
inline float lpCoef(float hz, float sr) {
    if (hz >= sr * 0.45f) return 1.0f;
    return onePole(hz, sr);
}

#ifndef FX_HALF_RATE
#define FX_HALF_RATE \
    0   // 1: the reverb and delay cores run at half the sample rate (set by the build; web/CMakeLists.txt)
#endif

// A 31-tap Kaiser halfband down and back up. At 44.1 kHz flat to 8 kHz, -6 dB at 11.025, -83 dB at 16. Latency 15
// samples each way.
constexpr int kHalfBandTaps = 8;   // odd taps each side; every even one but the centre is zero
constexpr float kHalfBandOdd[kHalfBandTaps] = {0.31304553f, -0.09122481f, 0.04153670f, -0.01922764f,
                                               0.00802032f, -0.00273444f, 0.00064225f, -0.00004963f};

// Written twice, at w and w + 32, so the filter reads one straight run. Heap (SDRAM on the board): AXI SRAM is full.
// Fused explicitly: unrolled, the compiler may fuse another pair and round differently.
inline float halfBandTap(float h, float s, float a) {
#if defined(__ARM_FEATURE_FMA) || defined(__FMA__)
    return __builtin_fmaf(h, s, a);
#else
    return a + h * s;
#endif
}

constexpr int kHalfRing = 32;
struct Decim2 {
    std::vector<float> ring;
    int w = 0;
    bool phase = false;
    void prepare() {
        ring.assign(2 * kHalfRing, 0.0f);
        w = 0;
        phase = false;
    }   // allocates: boot only
    void reset() {
        for (float& v : ring) v = 0.0f;
        w = 0;
        phase = false;
    }
    // true on every second call
    bool push(float in, float& out) {
        float* const x = ring.data();
        x[w] = in;
        x[w + kHalfRing] = in;
        const float* const c = x + w + kHalfRing - 15;
        w = (w + 1) & (kHalfRing - 1);
        phase = !phase;
        if (!phase) return false;
        float a = 0.5f * c[0];
#pragma GCC unroll 8   // -O2 keeps the loop otherwise: 7 instructions a tap on the M7, not 4
        for (int j = 0; j < kHalfBandTaps; ++j) a = halfBandTap(kHalfBandOdd[j], c[2 * j + 1] + c[-2 * j - 1], a);
        out = a;
        return true;
    }
};

struct Interp2 {
    std::vector<float> ring;
    int w = 0;
    void prepare() {
        ring.assign(2 * kHalfRing, 0.0f);
        w = 0;
    }   // allocates: boot only
    void reset() {
        for (float& v : ring) v = 0.0f;
        w = 0;
    }
    // `fresh`: `in` is a new half-rate sample (every second call)
    float push(bool fresh, float in) {
        float* const u = ring.data();
        const float v = fresh ? in : 0.0f;
        u[w] = v;
        u[w + kHalfRing] = v;
        const float* const c = u + w + kHalfRing - 15;
        w = (w + 1) & (kHalfRing - 1);
        if (!fresh) return c[0];   // a stuffed-in sample: the filter is a copy of it
        float a = 0.0f;
#pragma GCC unroll 8
        for (int j = 0; j < kHalfBandTaps; ++j) a = halfBandTap(kHalfBandOdd[j], c[2 * j + 1] + c[-2 * j - 1], a);
        return 2.0f * a;
    }
};

}   // namespace fx

#endif
