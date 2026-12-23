#ifndef __LEAN_LEAN_OLD_H
#define __LEAN_LEAN_OLD_H

// What only the retired voice (LeanPart.cpp) still uses of the lean primitives; the ones today's engines share are in firmware/src/lean/LeanDsp.h.
#include "lean/LeanDsp.h"

#include <nemesis/dsp/WavetableOscillator.h>

namespace lean {

// ---------------------------------------------------------------------------------------------------------------------------------
// Wavetable reading. Two neighbouring mips (picked from the pitch at each control block), one or two frames (position); 32-bit phase, linear
// interpolation inside a mip. The mip rule is the engine's: harmonics up to a quarter of the sample rate at the slot's pitch, crossfaded
// between the two mips that bracket the pitch.
struct MipRead {
    const nemesis::dsp::Real* f0 = nullptr;   // frame 0
    const nemesis::dsp::Real* f1 = nullptr;   // frame 1 (== f0 when the position sits on a frame)
    float mix = 0.0f;                        // weight of frame 1
    int shift = 21;                          // 32 - log2(length)
    uint32_t mask = 2047;
};
struct TableRef {
    MipRead a, b;
    float mipMix = 0.0f;                     // weight of mip b
};

inline void pickMip(const nemesis::dsp::Wavetable& wt, int mip, float pos, MipRead& t) {
    const int nf = wt.numFrames();
    const float fp = fclamp(pos, 0.0f, 1.0f) * (float)(nf - 1);
    int i0 = (int)fp;
    if (i0 > nf - 2) i0 = nf > 1 ? nf - 2 : 0;
    float fr = nf > 1 ? fp - (float)i0 : 0.0f;
    if (fr < 1.0f / 512.0f) fr = 0.0f;
    else if (fr > 1.0f - 1.0f / 512.0f) { fr = 0.0f; ++i0; }   // sitting on the next frame (the top one, a basic SIN): one frame to read, not two blended to nothing
    t.f0 = wt.frame(i0, mip);
    t.f1 = fr > 0.0f ? wt.frame(i0 + 1, mip) : t.f0;
    t.mix = fr;
    const int ml = wt.mipLength(mip);
    int lg = 0;
    while ((1 << lg) < ml) ++lg;
    t.shift = 32 - lg;
    t.mask = (uint32_t)ml - 1u;
}

// `inc`: cycles per sample of the slot. forceMip >= 0: that mip only (the sub: a pure sine).
inline void pickTable(const nemesis::dsp::Wavetable& wt, float pos, float inc, TableRef& t, int forceMip = -1) {
    const int top = wt.numMips() - 1;
    if (forceMip >= 0) { pickMip(wt, forceMip > top ? top : forceMip, pos, t.a); t.mipMix = 0.0f; return; }
    const float x = (float)wt.frameLength() * inc;
    float m = (x > 1e-6f ? fastLog2(x) : -20.0f) + 1.0f;   // kMipGuard: one octave toward the band-limited side
    m = fclamp(m, 0.0f, (float)top);
    int j0 = (int)m;
    const float fr = m - (float)j0;
    const int j1 = j0 < top ? j0 + 1 : top;
    pickMip(wt, j0, pos, t.a);
    t.mipMix = fr < 1.0f / 64.0f || j1 == j0 ? 0.0f : fr;
    if (t.mipMix > 0.0f) pickMip(wt, j1, pos, t.b);
}

inline float readMip(const MipRead& t, uint32_t phase) {
    const uint32_t i = phase >> t.shift, j = (i + 1u) & t.mask;
    const float fr = (float)(phase << (32 - t.shift)) * (1.0f / 4294967296.0f);   // the bits below the index
    const float a = (float)t.f0[i] + fr * ((float)t.f0[j] - (float)t.f0[i]);
    if (t.mix == 0.0f) return a;
    const float b = (float)t.f1[i] + fr * ((float)t.f1[j] - (float)t.f1[i]);
    return a + t.mix * (b - a);
}

inline float readTable(const TableRef& t, uint32_t phase) {
    const float a = readMip(t.a, phase);
    if (t.mipMix == 0.0f) return a;
    return a + t.mipMix * (readMip(t.b, phase) - a);
}

// The soft clip with first-order antiderivative anti-aliasing (softClipInt, lean/LeanDsp.h)
struct ClipAdaa {
    float xp = 0.0f, Fp = 0.0f;
    inline float tick(float x) {
        const float F = softClipInt(x), d = x - xp;
        const float y = fabsf(d) > 1e-4f ? (F - Fp) / d : softClip(0.5f * (x + xp));
        xp = x; Fp = F;
        return y;
    }
};

// Phase distortion, a sample at a time (pdCoef, lean/LeanDsp.h)
struct PdState { float x[32] = {}; int n = 0; };

// One base-rate sample: two oscillator steps at half the increment, then the half-band decimation. ph advances by inc.
// kTaps 1: the shortest half-band (1/4, 1/2, 1/4) on the same centre, so a voice can change between the two mid-note.
template <int kTaps = kPdTaps>
inline float pdTick(uint32_t& ph, uint32_t inc, const PdCoef& c, PdState& st, const PdTables& T) {
    const uint32_t half = inc >> 1;
    for (int s = 0; s < 2; ++s) {
        ph += half;
        const float x = (float)ph * (1.0f / 4294967296.0f);
        const float w = x < c.knee ? c.s0 * x : 0.5f + c.s1 * (x - c.knee);
        const float fi = w * 2048.0f;
        int i = (int)fi;
        if (i > 2047) i = 2047;
        const float y = T.sine[i] + (fi - (float)i) * (T.sine[i + 1] - T.sine[i]) - c.dc;
        st.x[st.n & 31] = y;
        ++st.n;
    }
    const int n = st.n - 1, m = n - 9;   // the newest sample is at n; the filter is centred 9 back
    float acc = 0.5f * st.x[m & 31];
    if (kTaps == 1) return acc + 0.25f * (st.x[(m - 1) & 31] + st.x[(m + 1) & 31]);
    for (int j = 0; j < kTaps; ++j) acc += T.h[j] * (st.x[(m - 2 * j - 1) & 31] + st.x[(m + 2 * j + 1) & 31]);
    return acc;
}

// A cascade of `poles` one-pole TPT stages (out = G*in + (1-G)*state, state = 2*out - state) with the feedback k around all of them solved in
// closed form, so the loop is exact and linear; a nonlinearity can sit before the loop (drive) and, for ACID, in the feedback term.
struct LadderCoef { float G = 0.1f, k = 0.0f, norm = 1.0f; };

inline LadderCoef ladderCoef(float cutoffHz, float k, float sr, int poles, float gCap = 1.0f) {
    const float fc = fclamp(cutoffHz, 8.0f, 0.49f * sr);
    const float g = fastTanPi(fc / sr);
    float G = g / (1.0f + g);
    if (G > gCap) G = gCap;
    float Gp = G;
    for (int i = 1; i < poles; ++i) Gp *= G;
    return {G, k, 1.0f / (1.0f + k * Gp)};
}

struct Ladder {
    float s[4] = {0, 0, 0, 0};
    float y3 = 0.0f;   // the last output of the third stage (ACID's feedback term)
    // `in` already carries any input gain and drive. POLES 3 or 4. extra: added to the loop input (ACID's feedback saturation).
    // STAGECLIP: every stage's input goes through the soft clip (CLASSIC, and the driven LADDER).
    template <int POLES, bool STAGECLIP>
    inline float tick(float in, const LadderCoef& c, float extra) {
        const float G = c.G, H = 1.0f - G;
        float S;
        if (POLES == 4) S = H * (G * G * G * s[0] + G * G * s[1] + G * s[2] + s[3]);
        else S = H * (G * G * s[0] + G * s[1] + s[2]);
        float u = (in + extra - c.k * S) * c.norm;
        if (STAGECLIP) u = softClip(u);
        const float o1 = G * u + H * s[0];
        const float i2 = STAGECLIP ? softClip(o1) : o1;
        const float o2 = G * i2 + H * s[1];
        const float i3 = STAGECLIP ? softClip(o2) : o2;
        const float o3 = G * i3 + H * s[2];
        s[0] = 2.0f * o1 - s[0];
        s[1] = 2.0f * o2 - s[1];
        s[2] = 2.0f * o3 - s[2];
        y3 = o3;
        if (POLES == 3) return o3;
        const float i4 = STAGECLIP ? softClip(o3) : o3;
        const float o4 = G * i4 + H * s[3];
        s[3] = 2.0f * o4 - s[3];
        return o4;
    }
};

// The drive in front of the ladder family: gain g = 1 + 6d, blended toward the soft clip as g rises (fully clipped from g = 2.5)
inline float driveIn(float x, float g, float mix) {
    const float y = g * x;
    return mix > 0.0f ? y + mix * (softClip(y) - y) : y;
}

}  // namespace lean

#endif
