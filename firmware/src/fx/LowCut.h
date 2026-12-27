#ifndef __FX_LOWCUT_H
#define __FX_LOWCUT_H

// LOW CUT: a second-order high pass (12 dB an octave, no peak) over a sound, or over its sides alone, which is MONO LOW: under the corner left and right
// are then one. It comes in and goes out by taking its low part away little by little, and a corner glides, so no turn clicks; off, nothing runs.
#include <math.h>

namespace fx {

class LowCut {
   public:
    static constexpr float kOffHz = 20.0f;      // at the foot of the knob there is none
    static constexpr float kGlideMs = 20.0f;
    static float perSample(float sampleRate) { return 1.0f / (kGlideMs * 0.001f * sampleRate); }   // the glide, as process() wants it
    void set(float hz, float sampleRate) {      // control rate
        to_ = hz > kOffHz * 1.001f ? 1.0f : 0.0f;
        if (to_ == 0.0f) return;                // (it goes out at the corner it had)
        const float w = 3.1415927f * hz / sampleRate;
        toG_ = w + w * w * w * (1.0f / 3.0f);   // tan, for corners this low
        if (part_ == 0.0f) g_ = toG_;
    }
    bool running() const { return part_ != 0.0f || to_ != 0.0f; }
    void both(float* l, float* r, int n, float glide);   // in place
    void sides(float* l, float* r, int n, float glide);
    void take(float* l, float* r, float* lowL, float* lowR, int n, float glide);   // what is under the corner into lowL and lowR, and out of l and r: added up again they are the sound itself
    void rest() {                               // silence: the knob lands, nothing is held
        for (float& v : z_) v = 0.0f;
        part_ = to_;
        g_ = toG_;
    }

   private:
    static constexpr int kStretch = 32;
    static constexpr float kWhole = 1.4142136f;   // of the band: all a high pass leaves out
    template <class Use> void each(int n, float glide, const Use& use) {
        for (int at = 0; at < n; at += kStretch) {
            const int m = n - at < kStretch ? n - at : kStretch;
            const float by = fminf((float)m * glide, 1.0f), was = part_;
            g_ += by * (toG_ - g_);
            part_ = to_ > part_ ? fminf(part_ + by, to_) : fmaxf(part_ - by, to_);
            use(at, m, was);
        }
    }
    // Zavalishin's state-variable filter: its low pass, and with `band` of its band pass what a high pass leaves out
    struct Law {
        float a, b, c;
        explicit Law(float g) : a(1.0f / (1.0f + g * (g + 1.4142136f))), b(g * a), c(g * b) {}
        __attribute__((always_inline)) float next(float x, float& p, float& q, float band) const {
            const float d = x - q, v = a * p + b * d, u = q + b * p + c * d;
            p = 2.0f * v - p;
            q = 2.0f * u - q;
            return band * v + u;
        }
    };
    float held(float s) const { return !running() || fabsf(s) < 1e-15f ? 0.0f : s; }   // (a tail lands on nothing)
    void lows(const float* x, float* low, int n, int side, float band, float was);
    float z_[4] = {};   // count-ok: two sides, a second-order filter
    float g_ = 0.0f, toG_ = 0.0f, part_ = 0.0f, to_ = 0.0f;   // the corner, and how much of what is under it goes
};

__attribute__((noinline)) inline void LowCut::lows(const float* x, float* low, int n, int side, float band, float was) {
    const Law k(g_);
    const float step = (part_ - was) / (float)n;
    float w = was, p = z_[2 * side], q = z_[2 * side + 1];
    for (int i = 0; i < n; ++i) {
        w += step;
        low[i] = w * k.next(x[i], p, q, band);
    }
    z_[2 * side] = held(p);
    z_[2 * side + 1] = held(q);
}

// Both sides in one loop, not lows() for each: a third less work, and ten lanes and the mix may run it
__attribute__((noinline)) inline void LowCut::both(float* l, float* r, int n, float glide) {
    each(n, glide, [&](int at, int m, float was) {
        const Law k(g_);
        const float step = (part_ - was) / (float)m;
        float w = was, p = z_[0], q = z_[1], p2 = z_[2], q2 = z_[3];
        for (int i = at; i < at + m; ++i) {
            w += step;
            l[i] -= w * k.next(l[i], p, q, kWhole);
            r[i] -= w * k.next(r[i], p2, q2, kWhole);
        }
        z_[0] = held(p), z_[1] = held(q), z_[2] = held(p2), z_[3] = held(q2);
    });
}

__attribute__((noinline)) inline void LowCut::sides(float* l, float* r, int n, float glide) {
    each(n, glide, [&](int at, int m, float was) {
        float low[kStretch];
        for (int i = 0; i < m; ++i) low[i] = 0.5f * (l[at + i] - r[at + i]);
        lows(low, low, m, 0, kWhole, was);
        for (int i = 0; i < m; ++i) l[at + i] -= low[i], r[at + i] += low[i];
    });
}

__attribute__((noinline)) inline void LowCut::take(float* l, float* r, float* lowL, float* lowR, int n, float glide) {
    each(n, glide, [&](int at, int m, float was) {
        lows(l + at, lowL + at, m, 0, 0.0f, was);
        lows(r + at, lowR + at, m, 1, 0.0f, was);
        for (int i = at; i < at + m; ++i) l[i] -= lowL[i], r[i] -= lowR[i];
    });
}

}  // namespace fx

#endif
