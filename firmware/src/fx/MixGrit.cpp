#include "fx/MixGrit.h"

#include <math.h>

namespace fx {

namespace col = engines::colour;

// How loud a mix runs into DRIVE, dB under full scale (colour::driveCut). Measured: with it the Starters stay within
// about 1.5 dB over the knob.
static constexpr int16_t kMixLoud = 16;
static constexpr float kGlideS = 0.03f;   // seconds for GRIT MIX's whole way

void MixGrit::process(float* l, float* r, float* wetL, float* wetR, int n, float sr) {
    if (!running()) return;
    if (!fade_.left && (now_[0] != drive_ || now_[1] != bits_ || now_[2] != rate_)) {
        fade_.was = p_;
        fade_.pan = {p_.gainL, p_.gainR};
        int16_t v[cap::kColourParams] = {};
        v[col::DRIVE] = now_[0] = drive_;
        v[col::BITS] = now_[1] = bits_;
        v[col::RATE] = now_[2] = rate_;
        v[col::LOUD] = kMixLoud;
        col::compile(v, sr, p_);
        col::begin(fade_, s_, p_);
    }
    for (int i = 0; i < n; ++i) wetL[i] = wetR[i] = 0.0f;
    if (fade_.left) col::processFade(fade_, s_, p_, 1.0f, sr, l, r, wetL, wetR, n);
    else col::process(s_, p_, sr, l, r, wetL, wetR, n);
    if (mix_ == 1.0f && toMix_ == 1.0f) {
        for (int i = 0; i < n; ++i) {
            l[i] = wetL[i];
            r[i] = wetR[i];
        }
        return;
    }
    const float by = (float)n / (kGlideS * sr),
                to = toMix_ > mix_ ? fminf(mix_ + by, toMix_) : fmaxf(mix_ - by, toMix_), step = (to - mix_) / (float)n;
    for (int i = 0; i < n; ++i) {
        const float w = mix_ + step * (float)(i + 1);
        l[i] += w * (wetL[i] - l[i]);
        r[i] += w * (wetR[i] - r[i]);
    }
    mix_ = to;
}

void MixGrit::reset() {
    fade_ = {};
    col::reset(s_);
    p_ = {};
    p_.gainL = p_.gainR = 1.0f;
    for (int16_t& v : now_) v = 0;
    mix_ = toMix_;
}

}   // namespace fx
