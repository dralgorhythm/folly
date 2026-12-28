#ifndef __LEAN_LEAN_DSP_H
#define __LEAN_LEAN_DSP_H

// DSP primitives, float only, no oversampling, from public techniques (Simper's TPT state-variable filter,
// phase-accumulator table reads, one-pole envelopes). Transcendental functions run once per control block, never per
// sample, and through the short polynomials below: a libm call is 100-250 cycles on the Cortex-M7.
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace lean {

// samples per control block: modulation, envelope targets and filter coefficients move at this rate
constexpr int kCtl = 16;
constexpr float kPi = 3.14159265358979f;
constexpr float kDbToOct = 0.16609640f, kOctToDb = 6.0205999f;   // of gain

// two instructions on the M7
__attribute__((always_inline)) inline float fclamp(float x, float lo, float hi) { return fminf(fmaxf(x, lo), hi); }

// rational: error below 0.4% over the range the filters use, hard-limited beyond +-3
inline float tanhFast(float x) {
    x = fclamp(x, -3.0f, 3.0f);
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Stand-ins for libm: least-squares fits on Chebyshev nodes.
inline int floorInt(float x) {
    const int i = (int)x;
    return i - (x < (float)i);
}   // floorf for |x| < 2e9

// relative error 1e-7; x is held to +-100
inline float fastExp2(float x) {
    x = fclamp(x, -100.0f, 100.0f);
    const int i = floorInt(x);
    const float f = x - (float)i;
    const float p = 0.99999990f +
        f * (0.69315462f + f * (0.24014077f + f * (0.05586328f + f * (0.0089462146f + f * 0.0018951073f))));
    const uint32_t bits = (uint32_t)(i + 127) << 23;
    float two;
    memcpy(&two, &bits, sizeof two);
    return p * two;
}

// for a normal x > 0, absolute error 1e-7: m into [0.707, 1.414), log2 m = s (c0 + c1 s^2 + c2 s^4), s = (m-1)/(m+1)
inline float fastLog2(float x) {
    uint32_t bits;
    memcpy(&bits, &x, sizeof bits);
    int e = (int)((bits >> 23) & 255u) - 127;
    bits = (bits & 0x7FFFFFu) | 0x3F800000u;
    float m;
    memcpy(&m, &bits, sizeof m);
    if (m > 1.41421356f) {
        m *= 0.5f;
        ++e;
    }
    const float s = (m - 1.0f) / (m + 1.0f), s2 = s * s;
    return (float)e + s * (2.88539026f + s2 * (0.96161518f + s2 * 0.59499344f));
}

// sin(2 pi p), p within a few cycles, error 1e-8
inline float fastSinCycles(float p) {
    float x = p - (float)floorInt(p);
    if (x > 0.5f) x -= 1.0f;
    if (x > 0.25f) x = 0.5f - x;
    else if (x < -0.25f) x = -0.5f - x;
    const float x2 = x * x;
    return x * (6.28318529f + x2 * (-41.3416850f + x2 * (81.6027660f + x2 * (-76.5878660f + x2 * 39.8098860f))));
}

// tan(pi u) for u in [0, 0.5): relative error 2e-7 up to u = 0.3, 4e-6 at 0.49
inline float fastTanPi(float u) {
    const float u2 = u * u;
    const float s =
        u * (3.14159265f + u2 * (-5.16771063f + u2 * (2.55008646f + u2 * (-0.59834271f + u2 * 0.07775372f))));
    const float c = 0.99999998f + u2 * (-4.93479472f + u2 * (4.05844240f + u2 * (-1.33205520f + u2 * 0.22002336f)));
    return s / c;
}

// For a loop whose next sample waits for this one's sums, as a filter's: the M7 waits longer for a fused multiply-add
// than for the two apart (PRISM's low pass, 16 samples on a card: 701 cycles fused, 524 apart).
#define DBOY_UNFUSED __attribute__((optimize("O2", "fp-contract=off")))

// Filters. Coefficients are set per control block and ramped across it.
struct SvfCoef {
    float a1, a2, a3, k;
};

inline SvfCoef svfCoef(float cutoffHz, float q, float sr) {
    const float fc = fclamp(cutoffHz, 8.0f, 0.45f * sr);
    const float g = fastTanPi(fc / sr);
    const float k = 1.0f / q;
    const float a1 = 1.0f / (1.0f + g * (g + k));
    return {a1, g * a1, g * g * a1, k};
}

struct Svf {
    float ic1 = 0.0f, ic2 = 0.0f;
};

// The filter over a run of samples. mode: 0 low pass, 1 band pass (gain Q at the cutoff), 2 high pass
struct SvfRun {
    const float a1, a2, a3, k;
    float ic1, ic2;
    SvfRun(const Svf& f, const SvfCoef& c) : a1(c.a1), a2(c.a2), a3(c.a3), k(c.k), ic1(f.ic1), ic2(f.ic2) {}
    inline float tick(float x, int mode) {
        const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return mode == 0 ? v2 : mode == 1 ? v1 : x - k * v1 - v2;
    }
    void keep(Svf& f) const {
        f.ic1 = ic1;
        f.ic2 = ic2;
    }
};
// Over a buffer; `out` may be `in`. The low pass takes both states straight from the last two and writes each sample
// beside the next one's sums: by way of v1 and v2 it waits for four sums in a row.
__attribute__((noinline)) DBOY_UNFUSED inline void svf(Svf& f, const SvfCoef& q, int mode, const float* in, float* out,
                                                       int n) {
    if (mode || n <= 0) {
        SvfRun r(f, q);
        for (int i = 0; i < n; ++i) out[i] = r.tick(in[i], mode);
        r.keep(f);
        return;
    }
    const float a = 2.0f * q.a1 - 1.0f, b = 2.0f * q.a2, c = 2.0f * q.a3;
    float d = in[0] - f.ic2, was = f.ic2;
    float s1 = a * f.ic1 + b * d, s2 = f.ic2 + b * f.ic1 + c * d;
    for (int i = 1; i < n; ++i) {
        d = in[i] - s2;
        const float low = 0.5f * (was + s2);
        was = s2;
        s2 = s2 + b * s1 + c * d;
        s1 = a * s1 + b * d;
        out[i - 1] = low;
    }
    out[n - 1] = 0.5f * (was + s2);
    f.ic1 = s1;
    f.ic2 = s2;
}

// x - x^3/3, held at +-2/3
inline float softClip(float x) {
    x = fclamp(x, -1.0f, 1.0f);
    return x - x * x * x * (1.0f / 3.0f);
}

// F for the soft clip with first-order antiderivative anti-aliasing (Parker et al., "Reducing the aliasing of nonlinear
// waveshaping using continuous-time convolution", DAFx 2016): y = (F(x) - F(x_prev)) / (x - x_prev).
inline float softClipInt(float x) {
    const float a = fabsf(x);
    return a < 1.0f ? x * x * (0.5f - x * x * (1.0f / 12.0f)) : (2.0f / 3.0f) * a - 0.25f;
}
// The phase-distortion oscillator: the phase p is bent by a two-segment map W (slope 0.5/d up to the knee d, 0.5/(1-d)
// after it) and read through a sine, y = sin(2 pi W(p)) - (2/pi)(2d - 1) (zero mean at every knee); d = 0.5 +
// amount*(shape - 0.5), kept two samples from the ends. Made at twice the rate, because its harmonics fold back at high
// pitch, and brought down through a 19-tap half-band FIR (Kaiser window).
struct PdCoef {
    float knee = 0.5f, s0 = 1.0f, s1 = 1.0f, dc = 0.0f;
};

inline PdCoef pdCoef(float amount, float shape, float incCycles) {
    float eps = 2.0f * incCycles;
    eps = eps < 1.0e-4f ? 1.0e-4f : (eps > 0.5f ? 0.5f : eps);
    const float d = fclamp(0.5f + fclamp(amount, 0.0f, 1.0f) * (fclamp(shape, 0.0f, 1.0f) - 0.5f), eps, 1.0f - eps);
    return {d, 0.5f / d, 0.5f / (1.0f - d), (2.0f / kPi) * (2.0f * d - 1.0f)};
}

constexpr int kPdTaps = 5;   // odd taps either side of the centre: 19 in all
struct PdTables {
    float sine[2049];
    float h[kPdTaps];   // at offsets 1, 3, 5, 7, 9 (the centre is 0.5)
    PdTables() {
        for (int i = 0; i <= 2048; ++i) sine[i] = sinf(2.0f * kPi * (float)i / 2048.0f);
        const float beta = 7.0f;
        auto i0 = [](float x) {
            float t = 1.0f, sum = 1.0f;
            for (int k = 1; k < 30; ++k) {
                t *= (x * 0.5f / (float)k) * (x * 0.5f / (float)k);
                sum += t;
            }
            return sum;
        };
        float tot = 0.5f;
        for (int j = 0; j < kPdTaps; ++j) {
            const float o = (float)(2 * j + 1), r = o / 10.0f;
            const float sgn = (j & 1) ? -1.0f : 1.0f;
            h[j] = sgn / (kPi * o) * i0(beta * sqrtf(1.0f - r * r)) / i0(beta);
            tot += 2.0f * h[j];
        }
        for (int j = 0; j < kPdTaps; ++j) h[j] /= tot;   // unity at DC
    }
};
inline const PdTables& pdTables() {
    static const PdTables t;
    return t;
}

// Targets in [-1, 1) joined by straight lines, one every `seg` samples.
struct SlowNoise {
    uint32_t s = 1;
    int seg = 1000, pos = 0;
    float v0 = 0.0f, v1 = 0.0f;
    static float draw(uint32_t& s) {
        s = s * 1664525u + 1013904223u;
        return (float)(int32_t)s * (1.0f / 2147483648.0f);
    }
    void seed(uint32_t sd, int segment) {
        s = sd;
        seg = segment < 1 ? 1 : segment;
        pos = 0;
        v0 = draw(s);
        v1 = draw(s);
    }
    float at() const { return v0 + (v1 - v0) * ((float)pos / (float)seg); }
    float advance(int n) {
        pos += n;
        while (pos >= seg) {
            pos -= seg;
            v0 = v1;
            v1 = draw(s);
        }
        return at();
    }
};

struct OnePoleHp {
    float z = 0.0f;
    inline float tick(float x, float a) {
        const float lp = z + a * (x - z);
        z = lp;
        return x - lp;
    }
};

}   // namespace lean

#endif
