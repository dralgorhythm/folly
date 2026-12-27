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
    void both(float* l, float* r, int n, float glide) { process<false>(l, r, n, glide); }   // in place
    void sides(float* l, float* r, int n, float glide) { process<true>(l, r, n, glide); }
    void take(float* l, float* r, float* lowL, float* lowR, int n, float glide);   // what is under the corner into lowL and lowR, and out of l and r: added up again they are the sound itself
    void rest() {                               // silence: the knob lands, nothing is held
        for (float& v : z_) v = 0.0f;
        part_ = to_;
        g_ = toG_;
    }

   private:
    template <bool SIDES> void process(float* l, float* r, int n, float glide);
    float z_[4] = {};   // count-ok: two sides, a second-order filter
    float g_ = 0.0f, toG_ = 0.0f, part_ = 0.0f, to_ = 0.0f;   // the corner, and how much of what is under it goes
};

// Zavalishin's state-variable filter: x less its low pass and its band
template <bool SIDES> void LowCut::process(float* l, float* r, int n, float glide) {
    constexpr float kDamp = 1.4142136f;
    const float by = fminf((float)n * glide, 1.0f), was = part_;
    g_ += by * (toG_ - g_);
    part_ = to_ > part_ ? fminf(part_ + by, to_) : fmaxf(part_ - by, to_);
    const float g = g_, a = 1.0f / (1.0f + g * (g + kDamp)), b = g * a, c = g * b, step = (part_ - was) / (float)n;
    float w = was, p = z_[0], q = z_[1], p2 = z_[2], q2 = z_[3];
    for (int i = 0; i < n; ++i) {
        w += step;
        const float x = SIDES ? 0.5f * (l[i] - r[i]) : l[i], d = x - q, v = a * p + b * d, u = q + b * p + c * d;
        p = 2.0f * v - p;
        q = 2.0f * u - q;
        const float low = w * (kDamp * v + u);
        l[i] -= low;
        if (SIDES) { r[i] += low; continue; }
        const float d2 = r[i] - q2, v2 = a * p2 + b * d2, u2 = q2 + b * p2 + c * d2;
        p2 = 2.0f * v2 - p2;
        q2 = 2.0f * u2 - q2;
        r[i] -= w * (kDamp * v2 + u2);
    }
    const auto held = [](float s) { return fabsf(s) < 1e-15f ? 0.0f : s; };   // (a tail lands on nothing)
    const bool out = !running();
    z_[0] = out ? 0.0f : held(p); z_[1] = out ? 0.0f : held(q); z_[2] = out ? 0.0f : held(p2); z_[3] = out ? 0.0f : held(q2);
}

inline void LowCut::take(float* l, float* r, float* lowL, float* lowR, int n, float glide) {
    constexpr float kDamp = 1.4142136f;
    const float by = fminf((float)n * glide, 1.0f), was = part_;
    g_ += by * (toG_ - g_);
    part_ = to_ > part_ ? fminf(part_ + by, to_) : fmaxf(part_ - by, to_);
    const float g = g_, a = 1.0f / (1.0f + g * (g + kDamp)), b = g * a, c = g * b, step = (part_ - was) / (float)n;
    for (int side = 0; side < 2; ++side) {
        float *const x = side ? r : l, *const low = side ? lowR : lowL;
        float w = was, p = z_[2 * side], q = z_[2 * side + 1];
        for (int i = 0; i < n; ++i) {
            w += step;
            const float d = x[i] - q, v = a * p + b * d, u = q + b * p + c * d;
            p = 2.0f * v - p;
            q = 2.0f * u - q;
            low[i] = w * u;
            x[i] -= low[i];
        }
        z_[2 * side] = fabsf(p) < 1e-15f ? 0.0f : p;
        z_[2 * side + 1] = fabsf(q) < 1e-15f ? 0.0f : q;
    }
}

}  // namespace fx

#endif
