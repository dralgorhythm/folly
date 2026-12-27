#include "fx/FxPunch.h"

#include "fx/FxModels.h"

#include <math.h>
#include <string.h>

namespace fx {

namespace colour = engines::colour;

void FxPunch::prepare(float sampleRate) {
    sr_ = sampleRate;
    amt_.setTime(kGlideMs, sampleRate, 1.0f);   // it lands within one unit of the knob (-1000..1000)
    repeat_.prepare(sampleRate);
    tape_.prepare(sampleRate, repeat_.ring(), repeat_.frames());
    reset();
}

void FxPunch::setModel(int model) {
    model = model < 0 || model >= MODELS ? FILTER : model;
    if (model == model_) return;
    model_ = model;
    colour::reset(s_);   // whichever it was, it starts clean
    on_ = false;
    amt_.snap(amt_.tgt);
    compiled_ = 0x7fffffff;
    tape_.stop();
    repeat_.stop();   // (no ring clear: control rate may be the audio interrupt; what it holds is only past mix)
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
    v[colour::ENV_DECAY] = 200;   // (no envelope: ENV is 0; a decay keeps the coefficient finite)
    // LEVEL 0 dB and PAN centre: unity, only the filter runs. After the first time only what moved: a sweep comes here on every block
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
    const int a = (int)lrintf(amt_.advance(n));   // glide: per call (a block), toward the knob
    held_ = hold_ && on_;
    hold_ = false;
    if (!held_ && (a != compiled_ || reso_ != compiledReso_)) {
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
