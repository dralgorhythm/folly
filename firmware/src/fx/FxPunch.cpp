#include "fx/FxPunch.h"

#include "core/Cold.h"
#include "fx/FxModels.h"

#include <math.h>
#include <string.h>

namespace fx {

namespace colour = engines::colour;

DBOY_ONCE void FxPunch::prepare(float sampleRate) {
    sr_ = sampleRate;
    amt_.setTime(kGlideMs, sampleRate, 1.0f);   // lands within one unit of the knob (-1000..1000)
    repeat_.prepare(sampleRate);
    tape_.prepare(sampleRate, repeat_.ring(), repeat_.frames());
    reset();
}

void FxPunch::setModel(int model) {
    model = model < 0 || model >= MODELS ? FILTER : model;
    if (model == model_) return;
    model_ = model;
    colour::reset(s_);
    on_ = false;
    amt_.snap(amt_.tgt);
    compiled_ = 0x7fffffff;
    tape_.stop();
    repeat_.stop();   // no ring clear: this may be the audio interrupt
}

void FxPunch::set(int amount, int reso) {
    raw_ = amount < -1000 ? -1000 : amount > 1000 ? 1000 : amount;
    amt_.set((float)raw_);
    reso_ = reso < 0 ? 0 : reso > 1000 ? 1000 : reso;
}

void FxPunch::reset() {
    colour::reset(s_);
    amt_.snap(amt_.tgt);
    compiled_ = 0x7fffffff;
    compiledReso_ = -1;
    on_ = false;
    repeat_.set(0, bpm_);
    repeat_.reset();
    tape_.stop();
}

void FxPunch::compile() {
    int16_t v[colour::kParams] = {};
    v[colour::FILTER] = (int16_t)punchFilter(compiled_);
    v[colour::RESO] = (int16_t)reso_;
    v[colour::ENV_DECAY] = 200;   // no envelope: a decay keeps the coefficient finite
    // Only the filter runs. After the first time, only what moved is compiled.
    if (compiledReso_ < 0) colour::compile(v, sr_, p_);
    else colour::lay(v, 1u << colour::FILTER | (reso_ != compiledReso_ ? 1u << colour::RESO : 0u), sr_, p_);
    compiledReso_ = reso_;
}

void FxPunch::process(float* l, float* r, int n) {
    if (model_ == REPEAT) {
        repeat_.set(raw_, bpm_);
        repeat_.process(l, r, n);
        return;
    }
    if (model_ == TAPE) {
        tape_.set(raw_, bpm_);
        tape_.process(l, r, n);
        return;
    }
    filter(l, r, n);
}

void FxPunch::filter(float* l, float* r, int n) {
    const int a = (int)lrintf(amt_.advance(n));
    held_ = hold_ && on_;
    hold_ = false;
    if (!held_ && (a != compiled_ || reso_ != compiledReso_)) {
        compiled_ = a;
        compile();
        if (p_.parts & colour::kFilter) last_ = p_;
    }
    const bool filter = (p_.parts & colour::kFilter) != 0;
    if (!filter && !on_) return;
    // one call's crossfade: a filter that starts or is let go mid-swing would step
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
    if (!filter) colour::reset(s_);
    on_ = filter;
}

}   // namespace fx
