#include "fx/FxReverb.h"

namespace fx {

static const float kLineMs[8] = {24.7f, 31.3f, 39.1f, 46.9f, 56.3f, 65.5f, 74.9f, 89.1f};   // upstream's Hall voicing
static constexpr int kHallLines = (int)(sizeof(kLineMs) / sizeof(kLineMs[0]));
static const float kDiffMs[4] = {4.8f, 7.3f, 10.0f, 12.7f};
static const float kSizeMin = 0.7f, kSizeMax = 1.5f;
static const float kDuckMs = 30.0f;   // the dip around a size change: ~43 dB down at the bottom (3 ms time constant)
static const float kProbeShort = 1.0f / 16.0f;   // setProbe(1): the lines' share of their length
static const float kFreezeInMs = 20.0f;          // the input's fade out (and back in) at FREEZE: the pre-delay and early taps would click

// each model's engine and, for the plate, its layout: one row per kReverbModels row, in order
struct ModelEngine {
    FxReverb::Engine engine;
    FxPlate::Layout layout;
};
static constexpr ModelEngine kEngines[] = {
    {FxReverb::Engine::Core, FxPlate::PLATE},     // HALL: the core
    {FxReverb::Engine::Plate, FxPlate::PLATE},    // PLATE
    {FxReverb::Engine::Plate, FxPlate::ROOM},     // ROOM
    {FxReverb::Engine::Spring, FxPlate::PLATE},   // SPRING (layout unused)
    {FxReverb::Engine::Plate, FxPlate::CLOUD},    // CLOUD
};
static_assert((int)(sizeof(kEngines) / sizeof(kEngines[0])) == kReverbModelCount, "one engine row per reverb model");

FxReverb::Engine FxReverb::engineOf(int m) { return kEngines[m].engine; }

// FREEZE's input fade, held for the block: stepped n samples' worth, so its time is the same whatever block the caller hands in; landed
// (always, but for the 20 ms around a freeze) it is not stepped at all
float FxReverb::inputGain(int n) {
    if (!inG_.held())
        for (int i = 0; i < n; ++i) inG_.next();
    return inG_.cur;
}

void FxReverb::prepare(float sr) {
    sr_ = sr;
#if FX_HALF_RATE
    const float coreSr = sr * 0.5f;   // everything in the core is in ms or Hz, so only the sample counts change
    dec_.prepare();
    upL_.prepare();
    upR_.prepare();
    wl_ = wr_ = 0.0f;
#else
    const float coreSr = sr;
#endif
    core_.prepare(coreSr, 8, nemesis::dsp::ReverbCore::Mixing::Hadamard, kLineMs[7] * kSizeMax + 2.0f, 200.0f);
    core_.setDiffuserCount(4);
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
    plate_.prepare(sr);
    spring_.prepare(sr);
    appliedSize_ = -1.0f;
    applyLines();
    core_.reset();
    pristine_ = true;
    clearing_ = false;   // (prepared again mid-change: every memory is silent, so it lands)
    reland_ = false;
    model_ = pending_;
    land();   // the boot model set in full, whatever the default is
}

// A model that is not sounding costs nothing, at control rate too: only the running model and the one a change is heading to are set. The
// incoming model is set in full when its memory has been cleared (process), so nothing it missed while idle is lost.
bool FxReverb::live(Engine e) const { return engineOf(model_) == e || engineOf(pending_) == e; }

void FxReverb::applyLines() {
    if (live(Engine::Core)) {
        const float s = (kSizeMin + (kSizeMax - kSizeMin) * size_) * (probe_ ? kProbeShort : 1.0f);
        for (int i = 0; i < kHallLines; ++i) core_.setLineDelayMs(i, kLineMs[i] * s);
    }
    if (live(Engine::Plate)) plate_.applySize();
    if (live(Engine::Spring)) spring_.applySize();
    appliedSize_ = size_;
}

void FxReverb::voice(int m) {
    const bool fz = frozen();
    const float decay = fz ? 0.0f : decay_;   // (0: each engine's freeze)
    const Engine e = engineOf(m);
    if (e == Engine::Core) {
        core_.setRt60Seconds(decay);
        core_.setDampingHz(fz ? 0.0f : damp_);
        core_.setDcBlockEnabled(!fz);   // (its gain near Nyquist is 2 / (1 + R) > 1: with nothing else losing, the held tail would grow)
        core_.setPreDelayMs(pre_);
#if FX_HALF_RATE
        core_.setModDepthSamples(fz ? 0.0f : mod_ * 3.0f);   // (samples of the half-rate lines; frozen, whole-sample reads lose nothing)
#else
        core_.setModDepthSamples(fz ? 0.0f : mod_ * 6.0f);
#endif
        core_.setInputHpHz(lowCut_);
    } else if (e == Engine::Spring) {
        spring_.set(size_, decay, damp_, pre_, mod_, lowCut_, character_);
    } else {
        plate_.set(size_, decay, damp_, pre_, fz ? 0.0f : mod_, lowCut_, character_);   // (frozen: the read unmoved, so not interpolated)
    }
}

void FxReverb::set(float size01, float decaySec, float dampHz, float preMs, float width01, float mod01, float lowCutHz, float returnLin) {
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
    ret_.set(returnLin);
    if (fabsf(size_ - appliedSize_) < 0.004f || duck_ != 0 || clearing_) return;
    if (pristine_) {   // nothing has played since the memory was cleared: the lines simply move
        applyLines();
        return;
    }
    // the Hall dips, then moves its lines at the bottom. A lean engine's line jump would go round its loop and come out a pass later, after
    // the dip, as a click: so it re-lands as a model change does (out, its memory silenced, the lines moved, back in). Its tail is cut
    if (engineOf(model_) == Engine::Core) duck_ = (int)(kDuckMs * 0.001f * sr_);
    else reland_ = true;
}

void FxReverb::setProbe(int probe) {
    probe_ = probe;
    plate_.setProbe(probe);   // (PLATE, ROOM, CLOUD: the ring folded into the cache)
    applyLines();
}

void FxReverb::setModel(int model) {
    if (model < 0 || model >= kReverbModelCount || model == pending_) return;
    pending_ = model;
    character_ = kReverbModels[model].characterDef;
    if (pristine_) {   // nothing has run since the memory was cleared (boot, a project load): no tail to cut, so no dip and no clear
        model_ = model;
        land();
    }
}

// the running model, set in full (it was not set while idle)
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
    width_.snap(width_.tgt);   // (nothing was coming out: what changed while it slept is simply there)
    ret_.snap(ret_.tgt);
    inG_.snap(inG_.tgt);
    if (fabsf(size_ - appliedSize_) > 0.0f) applyLines();
    duck_ = 0;
    reland_ = false;   // (the lines just moved, with nothing sounding)
    duckG_.snap(1.0f);
    if (pending_ != model_) {   // picked while asleep: nothing is sounding, so straight to silencing the new model's memory
        duckG_.snap(0.0f);
        model_ = pending_;
        clearing_ = true;
    }
}

float FxReverb::process(const float* in, float* outL, float* outR, int n) {
    // no dip under way and every smoother landed: the return, the dip's gain and the width are one number each for the block (what next()
    // would return every sample: Smooth::held), and the per-sample bookkeeping of the dip is skipped. Bit for bit the slow path.
    if (changing() && !clearing_ && duck_ == 0 && duckG_.tgt == 0.0f && duckG_.cur < 1e-4f) {
        model_ = pending_;   // faded out: change at the bottom, then silence the new model's memory before it is heard
        reland_ = false;
        clearing_ = true;
    }
    if (clearing_) {
        const Engine e = engineOf(model_);
        const bool done = e == Engine::Core ? core_.resetSome(kClearSlice) : e == Engine::Spring ? spring_.clearSome(kClearSlice) : plate_.clearSome(kClearSlice);
        for (int i = 0; i < n; ++i) outL[i] = outR[i] = 0.0f;
        if (done) {
            clearing_ = false;
            land();   // its memory is silent and its state reset by the last clear
        }
        return 0.0f;
    }
    pristine_ = false;   // an engine runs from here: its memory may hold sound
    if (changing() && duck_ == 0) duckG_.set(0.0f);   // a model change (or a lean re-land) waiting: fade the return out first
    if (engineOf(model_) != Engine::Core) return lean(in, outL, outR, n, duck_ == 0 && duckG_.tgt == 1.0f && duckG_.held() && ret_.held() && width_.held());
    const bool steady = duck_ == 0 && duckG_.tgt == 1.0f && duckG_.held() && ret_.held() && width_.held();
    const float half = 0.5f * inputGain(n);   // the input's share; 0.5 exactly, so bit for bit the plain sum, unless FREEZE has moved it
    float peak = 0.0f;
    for (int i = 0; i < n; ++i) {
        float g, wd;
        if (steady) {
            g = ret_.cur * duckG_.cur;
            wd = width_.cur;
        } else {
            if (duck_ > 0) {
                // the first half of the dip fades the return out; at the bottom the lines move; the second half fades back in
                const int total = (int)(kDuckMs * 0.001f * sr_);
                duckG_.set(duck_ > total / 2 ? 0.0f : 1.0f);
                if (duck_ == total / 2) applyLines();
                --duck_;
                if (duck_ == 0 && fabsf(size_ - appliedSize_) > 0.004f) duck_ = total;   // moved again meanwhile: another dip
            } else {
                duckG_.set(changing() ? 0.0f : 1.0f);   // (0: a model change is fading the return out)
            }
            g = ret_.next() * duckG_.next();
            wd = 0.0f;   // (stepped after the core, below)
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
        const float a0 = m + s, b0 = m - s;   // (the tail detector looks before the return and the dip)
        outL[i] = a0 * g;
        outR[i] = b0 * g;
        peak = fmaxf(peak, fmaxf(fabsf(a0), fabsf(b0)));   // (VMAXNM: a NaN is passed over, as a compare was)
    }
    return peak;
}

float FxReverb::lean(const float* in, float* outL, float* outR, int n, bool steady) {
    constexpr int kBlock = 64;   // count-ok: the engines' scratch block (FxSection hands in 64)
    float wl[kBlock], wr[kBlock];
    float peak = 0.0f;
    const float half = 0.5f * inputGain(n);   // (as the Hall's)
    for (int o = 0; o < n; o += kBlock) {
        const int m = n - o < kBlock ? n - o : kBlock;
        if (engineOf(model_) == Engine::Spring) spring_.process(in + o, wl, wr, m, half);   // (half folded into the engine's input gain)
        else plate_.process(in + o, wl, wr, m, half);
        // the width as two weights on the engine's sides (mid + side * width, folded), the return and the dip in them too; the tail
        // detector looks at the engine's own sides (the width only shares them out)
        if (steady) {
            const float g = ret_.cur * duckG_.cur, wd = width_.cur, p = 0.5f * (1.0f + wd) * g, q = 0.5f * (1.0f - wd) * g;
            for (int i = 0; i < m; ++i) {
                outL[o + i] = p * wl[i] + q * wr[i];
                outR[o + i] = q * wl[i] + p * wr[i];
                peak = fmaxf(peak, fmaxf(fabsf(wl[i]), fabsf(wr[i])));
            }
        } else {
            for (int i = 0; i < m; ++i) {
                duckG_.set(changing() ? 0.0f : 1.0f);   // (a lean engine's size change is a re-land: see set)
                const float g = ret_.next() * duckG_.next(), wd = width_.next(), p = 0.5f * (1.0f + wd) * g, q = 0.5f * (1.0f - wd) * g;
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
    if (clearing_ || changing()) {   // a change under way: every memory is silent now, so it simply lands
        clearing_ = false;
        reland_ = false;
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
    duck_ = 0;
    duckG_.snap(1.0f);
    width_.snap(width_.tgt);
    inG_.snap(inG_.tgt);
}

}  // namespace fx
