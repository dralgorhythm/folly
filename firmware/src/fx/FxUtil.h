#ifndef __FX_UTIL_H
#define __FX_UTIL_H

#include <math.h>
#include <stdint.h>

#include <vector>

// Small helpers shared by the effect wrappers: the upstream classes do not smooth their mix or makeup, so every
// level that a knob or a p-lock can move goes through a Smooth here; a step of any of them would click.
namespace fx {

inline float dbToLin(float db) { return powf(10.0f, db * 0.05f); }

// One-pole smoother, per sample. `ms` is the time to cover ~63% of a step.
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
    // next() would return cur, unchanged, and so would every call after it (the step has rounded away, or there is none): a loop may
    // read cur once instead of stepping the smoother per sample, bit for bit the same. Asked with next() itself, so it rounds as next() does.
    bool held() const {
        Smooth t = *this;
        return t.next() == cur;
    }
};

// Smooth's one-pole, stepped once a control block instead of once a sample: advance(n) moves it the n samples at once (the exact n-step
// one-pole, 1 - exp(-n / T)), and the block reads it as a straight line from where it was (from) to where it now is (from + step * (i + 1)
// at sample i). For a level, a delay time or a coefficient that moves slower than a block, which is every knob's glide: the per-sample
// smoother cost a multiply-add and a store per value per sample (FxChorus kept four), the ramp costs one expf per value per block that
// moves and nothing once it lands (it snaps to the target inside its land, so held() is exact and a resting knob costs a compare).
struct Ramp {
    float cur = 0.0f, tgt = 0.0f;
    float from = 0.0f, step = 0.0f;   // the last advance(): sample i of that block reads from + step * (i + 1)
    void setTime(float ms, float sr, float land = 1e-5f) {   // land: within this of the target it is there (Smooth::settled's 1e-5)
        perSample_ = 1.0f / (ms * 0.001f * sr);
        land_ = land;
        lastN_ = 0;
    }
    void snap(float v) {
        cur = tgt = from = v;
        step = 0.0f;
    }
    void set(float v) { tgt = v; }
    void jump(float v) {   // to v at once, the target kept: it glides on from there
        cur = from = v;
        step = 0.0f;
    }
    bool held() const { return cur == tgt; }
    // n samples on; returns cur (the block's last sample)
    float advance(int n) {
        from = cur;
        if (cur == tgt) {
            step = 0.0f;
            return cur;
        }
        if (n != lastN_) {   // the call's block size is fixed in practice: one expf when it changes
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

// Audio stored as int16 in an effect's ring (REPEAT's slice, DELAY's line): +-4.0 full scale (12 dB over the mix's full scale, room for a
// send's peaks and a feedback loop's swell), one step 1/8192 (-78 dB). Half the bytes of a float line, so twice the time in the same SDRAM
// and half the cache lines a read pulls. store16 is one multiply, a clamp (VMINNM/VMAXNM), a round to nearest (VRINTX: rintf is inline
// on the M7 where lrintf is a library call) and a convert: the error is zero-mean and under half a step, which a feedback loop needs
// (truncation pulls every pass the same way, toward zero).
constexpr float kStore16 = 8192.0f;
inline int16_t store16(float x) { return (int16_t)(int)rintf(fminf(fmaxf(x * kStore16, -32767.0f), 32767.0f)); }
// ... and cut toward zero, for a line one lane keeps to itself: rounded, a loop at FEEDBACK 60% and up keeps its last few steps for good, and the lane's effect never sleeps
inline int16_t cut16(float x) { return (int16_t)(int)fminf(fmaxf(x * kStore16, -32767.0f), 32767.0f); }
inline float load16(int16_t v) { return (float)v * (1.0f / kStore16); }

// A one-pole low-pass coefficient for a corner at hz.
inline float lpCoef(float hz, float sr) {
    if (hz >= sr * 0.45f) return 1.0f;
    return 1.0f - expf(-6.2831853f * hz / sr);
}

#ifndef FX_HALF_RATE
#define FX_HALF_RATE 0   // 1: the reverb and delay cores run at half the sample rate (the board and the page's better module do; web/CMakeLists.txt)
#endif

// ---- half-rate processing (FX_HALF_RATE): a 31-tap Kaiser halfband (flat to 8 kHz at 44.1 kHz, -0.5 dB at 9, -6 dB at the new Nyquist 11.025, -24 dB at 13, -83 dB at 16) to go
// down to half the rate and come back up, so a reverb or delay core runs half as often. Latency 15 samples each way at the full rate (0.68 ms in all). Streaming: call push()
// once per full-rate sample; the decimator says when a half-rate sample is ready, the interpolator is told when a new one arrives.
constexpr int kHalfBandTaps = 8;   // the odd taps on each side of the centre (31 in all, every even one but the centre is zero)
constexpr float kHalfBandOdd[kHalfBandTaps] = {0.31304553f, -0.09122481f, 0.04153670f, -0.01922764f, 0.00802032f, -0.00273444f, 0.00064225f, -0.00004963f};

// The rings are written twice, at w and w + 32, so the filter reads one straight run of 32 with no wrap (a fixed offset per tap). The
// arithmetic, and its order, is the masked ring's: the output is bit for bit the same. The doubled rings live on the heap (SDRAM on the
// board, small enough to stay in the D-cache), allocated by prepare() at boot: inline they would add 1 KB to AXI SRAM, which is full.
// One tap, a + h * s. Where the target fuses multiply-add (the M7, x86-64 with FMA), as the fused instruction itself: unrolled, the
// compiler may otherwise fuse a different pair (0.5 * c[0] + h * s) and round differently from the loop the board has always run.
inline float halfBandTap(float h, float s, float a) {
#if defined(__ARM_FEATURE_FMA) || defined(__FMA__)
    return __builtin_fmaf(h, s, a);
#else
    return a + h * s;
#endif
}

constexpr int kHalfRing = 32;   // the filter's span (31 taps) rounded up to a power of two
struct Decim2 {
    std::vector<float> ring;
    int w = 0;   // where the next sample goes (0..31)
    bool phase = false;
    void prepare() { ring.assign(2 * kHalfRing, 0.0f); w = 0; phase = false; }   // boot only: allocates
    void reset() { for (float& v : ring) v = 0.0f; w = 0; phase = false; }
    // returns true on every second call, with the half-rate sample in `out`
    bool push(float in, float& out) {
        float* const x = ring.data();
        x[w] = in;
        x[w + kHalfRing] = in;
        const float* const c = x + w + kHalfRing - 15;   // the centre of the filter: 15 behind the newest
        w = (w + 1) & (kHalfRing - 1);
        phase = !phase;
        if (!phase) return false;   // (the first of each pair only stores)
        float a = 0.5f * c[0];
#pragma GCC unroll 8   // (-O2 keeps the loop otherwise: a tap is then 4 instructions on the M7, not 7)
        for (int j = 0; j < kHalfBandTaps; ++j) a = halfBandTap(kHalfBandOdd[j], c[2 * j + 1] + c[-2 * j - 1], a);
        out = a;
        return true;
    }
};

struct Interp2 {
    std::vector<float> ring;
    int w = 0;
    void prepare() { ring.assign(2 * kHalfRing, 0.0f); w = 0; }   // boot only: allocates
    void reset() { for (float& v : ring) v = 0.0f; w = 0; }
    // call once per full-rate sample; `fresh` = a new half-rate sample `in` arrives now (every second call), else in is ignored
    float push(bool fresh, float in) {
        float* const u = ring.data();
        const float v = fresh ? in : 0.0f;
        u[w] = v;
        u[w + kHalfRing] = v;
        const float* const c = u + w + kHalfRing - 15;   // the filter's centre
        w = (w + 1) & (kHalfRing - 1);
        if (!fresh) return c[0];   // the centre is a stuffed-in sample: the filter reduces to a copy of it (2 x h[0] = 1)
        float a = 0.0f;
#pragma GCC unroll 8
        for (int j = 0; j < kHalfBandTaps; ++j) a = halfBandTap(kHalfBandOdd[j], c[2 * j + 1] + c[-2 * j - 1], a);
        return 2.0f * a;
    }
};


}  // namespace fx

#endif
