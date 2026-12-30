#include "fx/FxReverb.h"
#include "core/Cold.h"

namespace fx {

static const float kLineMs[8] = {24.7f, 31.3f, 39.1f, 46.9f, 56.3f, 65.5f, 74.9f, 89.1f};
static constexpr int kHallLines = (int)(sizeof(kLineMs) / sizeof(kLineMs[0]));
static const float kDiffMs[4] = {4.8f, 7.3f, 10.0f, 12.7f};
static const float kSizeMin = 0.7f, kSizeMax = 1.5f;
static const float kFreezeInMs = 20.0f;   // a step would click

// a row per kReverbModels row, in order
struct ModelEngine {
    FxReverb::Engine engine;
    FxPlate::Layout layout;
};
static constexpr ModelEngine kEngines[] = {
    {FxReverb::Engine::Core, FxPlate::PLATE},   // HALL
    {FxReverb::Engine::Plate, FxPlate::PLATE},  {FxReverb::Engine::Plate, FxPlate::ROOM},
    {FxReverb::Engine::Spring, FxPlate::PLATE}, {FxReverb::Engine::Plate, FxPlate::CLOUD},
};
static_assert((int)(sizeof(kEngines) / sizeof(kEngines[0])) == kReverbModelCount, "one engine row per reverb model");

FxReverb::Engine FxReverb::engineOf(int m) { return kEngines[m].engine; }

// n samples' worth, so its time doesn't depend on the block
float FxReverb::inputGain(int n) {
    if (!inG_.held())
        for (int i = 0; i < n; ++i) inG_.next();
    return inG_.cur;
}

DBOY_COLD void FxReverb::prepare(float sr) {
    sr_ = sr;
#if FX_HALF_RATE
    const float coreSr = sr * 0.5f;   // the core is in ms and Hz: only the sample counts change
    dec_.prepare();
    upL_.prepare();
    upR_.prepare();
    wl_ = wr_ = 0.0f;
#else
    const float coreSr = sr;
#endif
    using nemesis::dsp::Real;   // a double in some builds, never the board's
    wants_[(int)Engine::Core] =
        core_.prepare(coreSr, kLineMs[7] * kSizeMax + 2.0f, 200.0f) * (sizeof(Real) / sizeof(float));
    wants_[(int)Engine::Plate] = plate_.prepare(sr);
    wants_[(int)Engine::Spring] = spring_.prepare(sr);
    size_t most = 0;
    for (size_t n : wants_) most = n > most ? n : most;
    room_.assign(most, 0.0f);
    core_.useLines(reinterpret_cast<Real*>(room_.data()));
    plate_.useLines(room_.data());
    spring_.useLines(room_.data());
    for (int i = 0; i < 4; ++i) core_.setDiffuserDelayMs(i, kDiffMs[i]);
    core_.setDiffusion(kHallDiffusion);
    core_.setInputLpHz(10000.0f);
    core_.setModRateHz(0.6f);
    core_.setRt60Seconds(2.5f);
    ret_.setTime(8.0f, sr);
    ret_.snap(0.0f);
    duckG_.setTime(3.0f, sr);
    duckG_.snap(1.0f);
    width_.setTime(20.0f, sr);
    width_.snap(1.0f);
    inG_.setTime(kFreezeInMs, sr);
    inG_.snap(1.0f);
    plate_.reset();
    spring_.reset();
    appliedSize_ = -1.0f;
    applyLines();
    core_.reset();
    pristine_ = true;
    clearedTo_ = -1;   // every memory is silent, so a change under way lands
    model_ = pending_;
    land();
}

// land() sets an incoming model in full, so only these are set at control rate
bool FxReverb::live(Engine e) const { return engineOf(model_) == e || engineOf(pending_) == e; }

void FxReverb::hallLines() {
    const float s = kSizeMin + (kSizeMax - kSizeMin) * size_;
    for (int i = 0; i < kHallLines; ++i) core_.setLineDelayMs(i, kLineMs[i] * s);
}

void FxReverb::applyLines() {
    if (live(Engine::Core)) {
        hallLines();
        core_.landLineDelays();
    }
    if (live(Engine::Plate)) plate_.applySize();
    if (live(Engine::Spring)) spring_.applySize();
    appliedSize_ = size_;
}

void FxReverb::glideLines() {
    const Engine e = engineOf(model_);
    if (e == Engine::Core) {
        hallLines();
        core_.glideLineDelays();
    } else if (e == Engine::Spring) spring_.glideSize();
    else plate_.glideSize();
    appliedSize_ = size_;
}

DBOY_COLD void FxReverb::voice(int m) {
    const bool fz = frozen();
    const float decay = fz ? 0.0f : decay_;   // 0: each engine's freeze
    const Engine e = engineOf(m);
    if (e == Engine::Core) {
        core_.setRt60Seconds(decay);
        core_.setDampingHz(fz ? 0.0f : damp_);
        // its gain near Nyquist is over 1: a frozen tail would grow
        core_.setDcBlockEnabled(!fz);
        core_.setPreDelayMs(pre_);
#if FX_HALF_RATE
        // samples of the half-rate lines; frozen, whole-sample reads lose nothing
        core_.setModDepthSamples(fz ? 0.0f : mod_ * 3.0f);
#else
        core_.setModDepthSamples(fz ? 0.0f : mod_ * 6.0f);
#endif
        core_.setInputHpHz(lowCut_);
    } else if (e == Engine::Spring) {
        spring_.set(size_, decay, damp_, pre_, mod_, lowCut_, character_);
    } else {
        // frozen: the read is unmoved, so not interpolated
        plate_.set(size_, decay, damp_, pre_, fz ? 0.0f : mod_, lowCut_, character_);
    }
}

DBOY_COLD void FxReverb::set(float size01, float decaySec, float dampHz, float preMs, float width01, float mod01,
                             float lowCutHz, float returnLin) {
    size_ = size01;
    decay_ = decaySec;
    width_.set(width01);
    damp_ = dampHz;
    pre_ = preMs;
    mod_ = mod01;
    lowCut_ = lowCutHz;
    inG_.set(frozen() ? 0.0f : 1.0f);
    voice(model_);
    if (pending_ != model_) voice(pending_);
    return_ = returnLin;
    level();
    if ((fabsf(size_ - appliedSize_) < 0.004f && !plate_.resized()) || clearing()) return;
    if (pristine_) {
        applyLines();
        return;
    }
    // a jump would click each time round the loop
    glideLines();
}

void FxReverb::setModel(int model) {
    if (model < 0 || model >= kReverbModelCount || model == pending_) return;
    pending_ = model;
    character_ = kReverbModels[model].characterDef;
    if (pristine_) {
        model_ = model;
        level();
        land();
    }
}

// set in full: it was not set while idle
void FxReverb::land() {
    const Engine e = engineOf(model_);
    if (e == Engine::Core) core_.setDiffusion(hallDiffusion());
    if (e == Engine::Plate) plate_.setLayout(kEngines[model_].layout);
    voice(model_);
    applyLines();
}

void FxReverb::setCharacter(float c01) {
    character_ = c01 < 0.0f ? 0.0f : c01 > 1.0f ? 1.0f : c01;
    if (model_ == HALL && pending_ == HALL) core_.setDiffusion(hallDiffusion());
    else if (engineOf(pending_) != Engine::Core) voice(pending_);
}

void FxReverb::wake() {
    width_.snap(width_.tgt);
    ret_.snap(ret_.tgt);
    inG_.snap(inG_.tgt);
    if (fabsf(size_ - appliedSize_) > 0.0f || plate_.resized()) applyLines();
    duckG_.snap(1.0f);
    if (pending_ != model_) {   // straight to silencing the new model's memory
        duckG_.snap(0.0f);
        model_ = pending_;
        level();
        ret_.snap(ret_.tgt);
        clearedTo_ = 0;
    }
}

float FxReverb::process(const float* in, float* outL, float* outR, int n) {
    if (changing() && !clearing() && duckG_.tgt == 0.0f && duckG_.cur < 1e-4f) {
        model_ = pending_;   // faded out: change here, then silence the new model's memory before it is heard
        level();
        ret_.snap(ret_.tgt);
        clearedTo_ = 0;
    }
    if (clearing()) {
        const Engine e = engineOf(model_);
        if (e == Engine::Core) clearedTo_ = core_.resetSome(kClearSlice, clearedTo_);
        else if (e == Engine::Spring) clearedTo_ = spring_.clearSome(kClearSlice, clearedTo_);
        else clearedTo_ = plate_.clearSome(kClearSlice, clearedTo_);
        for (int i = 0; i < n; ++i) outL[i] = outR[i] = 0.0f;
        if (!clearing()) land();
        return 0.0f;
    }
    pristine_ = false;
    if (changing()) duckG_.set(0.0f);
    if (engineOf(model_) != Engine::Core)
        return lean(in, outL, outR, n, duckG_.tgt == 1.0f && duckG_.held() && ret_.held() && width_.held());
    const bool steady = duckG_.tgt == 1.0f && duckG_.held() && ret_.held() && width_.held();
    const float half = 0.5f * inputGain(n);
    float peak = 0.0f;
    for (int i = 0; i < n; ++i) {
        float g, wd;
        if (steady) {
            g = ret_.cur * duckG_.cur;
            wd = width_.cur;
        } else {
            duckG_.set(changing() ? 0.0f : 1.0f);
            g = ret_.next() * duckG_.next();
            wd = 0.0f;
        }
#if FX_HALF_RATE
        float down;
        const bool fresh = dec_.push(half * in[i], down);
        if (fresh) {
            const nemesis::dsp::ReverbCore::Stereo h = core_.processSample(down);
            wl_ = h.l;
            wr_ = h.r;
        }
        const float wL = upL_.push(fresh, wl_), wR = upR_.push(fresh, wr_);
#else
        const nemesis::dsp::ReverbCore::Stereo w = core_.processSample(half * in[i]);
        const float wL = w.l, wR = w.r;
#endif
        if (!steady) wd = width_.next();
        const float m = 0.5f * (wL + wR), s = 0.5f * (wL - wR) * wd;
        const float a0 = m + s, b0 = m - s;   // before the return
        outL[i] = a0 * g;
        outR[i] = b0 * g;
        peak = fmaxf(peak, fmaxf(fabsf(a0), fabsf(b0)));   // VMAXNM: a NaN is passed over
    }
    return peak;
}

float FxReverb::lean(const float* in, float* outL, float* outR, int n, bool steady) {
    constexpr int kBlock = 64;   // at least what FxSection hands in
    float wl[kBlock], wr[kBlock];
    float peak = 0.0f;
    const float half = 0.5f * inputGain(n);   // 0.5 exactly unless FREEZE has moved it
    for (int o = 0; o < n; o += kBlock) {
        const int m = n - o < kBlock ? n - o : kBlock;
        if (engineOf(model_) == Engine::Spring) spring_.process(in + o, wl, wr, m, half);
        else plate_.process(in + o, wl, wr, m, half);
        // WIDTH as two weights on the engine's sides, with the gains in them
        if (steady) {
            const float g = ret_.cur * duckG_.cur, wd = width_.cur, p = 0.5f * (1.0f + wd) * g,
                        q = 0.5f * (1.0f - wd) * g;
            for (int i = 0; i < m; ++i) {
                outL[o + i] = p * wl[i] + q * wr[i];
                outR[o + i] = q * wl[i] + p * wr[i];
                peak = fmaxf(peak, fmaxf(fabsf(wl[i]), fabsf(wr[i])));
            }
        } else {
            for (int i = 0; i < m; ++i) {
                duckG_.set(changing() ? 0.0f : 1.0f);
                const float g = ret_.next() * duckG_.next(), wd = width_.next(), p = 0.5f * (1.0f + wd) * g,
                            q = 0.5f * (1.0f - wd) * g;
                outL[o + i] = p * wl[i] + q * wr[i];
                outR[o + i] = q * wl[i] + p * wr[i];
                peak = fmaxf(peak, fmaxf(fabsf(wl[i]), fabsf(wr[i])));
            }
        }
    }
    return peak;
}

void FxReverb::reset() {
    core_.reset();
    plate_.reset();
    spring_.reset();
    pristine_ = true;
    if (clearing() || changing()) {   // every memory is silent, so a change under way lands
        clearedTo_ = -1;
        model_ = pending_;
        land();
    }
#if FX_HALF_RATE
    dec_.prepare();
    upL_.prepare();
    upR_.prepare();
    wl_ = wr_ = 0.0f;
#endif
    ret_.cur = 0.0f;
    duckG_.snap(1.0f);
    width_.snap(width_.tgt);
    inG_.snap(inG_.tgt);
}

}   // namespace fx
