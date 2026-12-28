#pragma once

// The mix's sums. Four samples a pass: one at a time, the M7 stands and waits for each product before it can store it.
// Each is there once, out of line; a sample sums in the order written, whatever `n`.
namespace lean {

template <class F>
__attribute__((always_inline)) inline void fours(int n, F f) {
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        f(i);
        f(i + 1);
        f(i + 2);
        f(i + 3);
    }
    for (; i < n; ++i) f(i);
}

#define DBOY_MIX __attribute__((noinline, optimize("O2"))) inline

// one signal; returns its peak
DBOY_MIX float add(float* __restrict out, const float* __restrict in, int n) {
    float peak = 0.0f;
    fours(n, [&](int i) {
        out[i] += in[i];
        peak = fmaxf(peak, fabsf(in[i]));
    });
    return peak;
}
// one signal to two sides
DBOY_MIX void add(float* __restrict l, float* __restrict r, const float* __restrict in, float gl, float gr, int n) {
    fours(n, [&](int i) {
        l[i] += in[i] * gl;
        r[i] += in[i] * gr;
    });
}
DBOY_MIX void add(float* __restrict l, float* __restrict r, const float* __restrict inL, const float* __restrict inR,
                  float gl, float gr, int n) {
    fours(n, [&](int i) { l[i] += inL[i] * gl; });
    fours(n, [&](int i) { r[i] += inR[i] * gr; });
}
// the gains take a step before each sample
DBOY_MIX void glide(float* __restrict l, float* __restrict r, const float* __restrict inL, const float* __restrict inR,
                    float gl, float gr, float dl, float dr, int n) {
    fours(n, [&](int i) { l[i] += inL[i] * (gl += dl); });
    fours(n, [&](int i) { r[i] += inR[i] * (gr += dr); });
}
DBOY_MIX void add(float* __restrict out, const float* __restrict a, float ga, const float* __restrict b, float gb,
                  int n) {
    fours(n, [&](int i) { out[i] += a[i] * ga + b[i] * gb; });
}
DBOY_MIX void add(float* __restrict out, const float* __restrict a, const float* __restrict b,
                  const float* __restrict c, const float* __restrict d, int n) {
    fours(n, [&](int i) { out[i] = out[i] + a[i] + b[i] + c[i] + d[i]; });
}
// x times its gain; the sum of its squares after, in two halves so neither waits for the other
DBOY_MIX float scale(float* __restrict x, float gain, int n) {
    float energy = 0.0f, other = 0.0f;
    fours(n, [&](int i) {
        x[i] *= gain;
        const float was = other;
        other = energy + x[i] * x[i];
        energy = was;
    });
    return energy + other;
}

#undef DBOY_MIX

}   // namespace lean
