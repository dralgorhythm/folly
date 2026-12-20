#include "fx/FxPunch.h"

#include <math.h>
#include <string.h>

namespace fx {

namespace colour = engines::colour;

void FxPunch::prepare(float sampleRate) {
    sr_ = sampleRate;
    repeat_.prepare(sampleRate);
    reset();
}

void FxPunch::setModel(int model) {
    model = model < 0 || model >= MODELS ? FILTER : model;
    if (model == model_) return;
    model_ = model;
    colour::reset(s_);   // whichever it was, it starts clean
    on_ = false;
    amt_ = want_;
    compiled_ = 0x7fffffff;
    repeat_.stop();   // (no ring clear: control rate may be the audio interrupt; what it holds is only past mix)
}

void FxPunch::set(int amount, int reso) {
    raw_ = amount < -1000 ? -1000 : amount > 1000 ? 1000 : amount;
    want_ = (float)raw_;
    reso_ = reso < 0 ? 0 : reso > 1000 ? 1000 : reso;
}

void FxPunch::reset() {
    colour::reset(s_);
    amt_ = want_;
    compiled_ = 0x7fffffff;
    compiledReso_ = -1;
    on_ = false;
    repeat_.set(0, bpm_);
    repeat_.reset();
}

void FxPunch::compile() {
    int16_t v[colour::kParams] = {};
    v[colour::FILTER] = (int16_t)compiled_;
    v[colour::RESO] = (int16_t)reso_;
    v[colour::ENV_DECAY] = 200;   // (no envelope: ENV is 0; a decay keeps the coefficient finite)
    colour::compile(v, sr_, p_);  // LEVEL 0 dB and PAN centre: unity, only the filter runs
    compiledReso_ = reso_;
}

void FxPunch::process(float* l, float* r, int n) {
    if (model_ == REPEAT) {
        repeat_.set(raw_, bpm_);
        repeat_.process(l, r, n);
        return;
    }
    filter(l, r, n);
}

void FxPunch::filter(float* l, float* r, int n) {
    if (amt_ != want_) {   // glide: per call (a block), toward the knob
        const float k = 1.0f - expf(-(float)n / (kGlideMs * 0.001f * sr_));
        amt_ += (want_ - amt_) * k;
        if (fabsf(want_ - amt_) < 1.0f) amt_ = want_;
    }
    const int a = (int)lrintf(amt_);
    if (a != compiled_ || reso_ != compiledReso_) {
        compiled_ = a;
        compile();
        if (p_.parts & colour::kFilter) last_ = p_;
    }
    const bool filter = (p_.parts & colour::kFilter) != 0;
    if (!filter && !on_) return;
    // in or out of the dead zone: one call's crossfade between the dry mix and the filter (a filter starting from rest, or let go mid-swing,
    // would step), then the filter alone, or nothing
    const bool fade = filter != on_;
    float inL[kMaxCall], inR[kMaxCall];
    for (int i = 0; i < n; i += kMaxCall) {
        const int m = n - i < kMaxCall ? n - i : kMaxCall;
        memcpy(inL, l + i, sizeof(float) * (size_t)m);
        memcpy(inR, r + i, sizeof(float) * (size_t)m);
        memset(l + i, 0, sizeof(float) * (size_t)m);
        memset(r + i, 0, sizeof(float) * (size_t)m);
        colour::process(s_, last_, sr_, inL, inR, l + i, r + i, m);
        if (fade)
            for (int k = 0; k < m; ++k) {
                const float w = (float)(i + k + 1) / (float)n, wet = filter ? w : 1.0f - w;
                l[i + k] = inL[k] + (l[i + k] - inL[k]) * wet;
                r[i + k] = inR[k] + (r[i + k] - inR[k]) * wet;
            }
    }
    if (filter) last_ = p_;
    if (!filter) colour::reset(s_);   // out: it starts clean next time
    on_ = filter;
}

}  // namespace fx
