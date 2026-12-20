#include "fx/FxDelay.h"

namespace fx {

static const float kGlideMs = 120.0f;    // a time change glides (tape-like) instead of jumping: MOD and TAPE's wow need it
static const float kDuckMs = 30.0f;      // the dip around a model change: out over the first half, in over the second
static const float kSmearMs = 7.3f;      // DIGITAL's SMEAR allpass
static const float kLoresMaxHold = 16.0f;   // LORES at full CRUSH: one new sample in 16 (2.76 kHz at 44.1 kHz)
static const float kLoresBits = 16.0f, kLoresBitsDrop = 12.0f;   // LORES: 16 bits at CRUSH 0 down to 4 at full
static const float kRevFadeMin = 0.05f;   // REVERSE at SWELL 0: each head fades over 5% of its slice (a cut, the reversed attack is clear)
static const float kMinRead = 2.0f;      // the shortest read distance: the upper neighbour of the interpolation is always written

static float onePole(float hz, float sr) { return 1.0f - expf(-6.2831853f * hz / sr); }
static int pow2Above(int n) { int p = 1; while (p < n) p <<= 1; return p; }
// TAPE's saturation: odd cubic, flat at +-1.5 in, +-1 out (unity slope at 0, so drive / invDrive keep the small signal level)
static inline float sat(float x) {
    x = x > 1.5f ? 1.5f : x < -1.5f ? -1.5f : x;
    return x - 0.14814815f * x * x * x;
}

void FxDelay::prepare(float sr) {
    sr_ = sr;
    const int size = pow2Above((int)(kMaxMs * 0.001f * sr) + 64);
    ringL_.assign(size, 0.0f);
    ringR_.assign(size, 0.0f);
    mask_ = size - 1;
    apLen_ = (int)(kSmearMs * 0.001f * sr);
    const int ap = pow2Above(apLen_ + 1);
    apL_.assign(ap, 0.0f);
    apR_.assign(ap, 0.0f);
    apMask_ = ap - 1;
    glide_ = 1.0f / (kGlideMs * 0.001f * sr);   // per sample; a block of n glides by 1 - exp(-n * glide_)
    kHp_ = onePole(150.0f, sr);
    ret_.setTime(8.0f, sr);
    ret_.snap(0.0f);
    duckG_.setTime(3.0f, sr);
    duckG_.snap(1.0f);
    model_ = pending_ = DIGITAL;
    character_ = kDelayModels[DIGITAL].characterDef;
    voiceCharacter();
    reset();
    wake();
}

void FxDelay::set(float timeMs, float feedback, float toneHz, float spread, float mod, float hpfHz, float returnLin) {
    timeMs_ = timeMs < 1.0f ? 1.0f : timeMs > kMaxMs - 60.0f ? kMaxMs - 60.0f : timeMs;
    spread_ = spread;
    mod_ = mod;
    fb_ = feedback;
    toneHz_ = toneHz;
    kHp_ = onePole(hpfHz, sr_);
    voiceCharacter();
    ret_.set(returnLin);
}

void FxDelay::setModel(int model) {
    if (model < 0 || model >= kDelayModelCount || model == pending_) return;
    pending_ = model;
    character_ = kDelayModels[model].characterDef;
    if (duck_ == 0) duck_ = (int)(kDuckMs * 0.001f * sr_);
}

void FxDelay::setCharacter(float c01) {
    character_ = c01 < 0.0f ? 0.0f : c01 > 1.0f ? 1.0f : c01;
    voiceCharacter();
}

void FxDelay::voiceCharacter() {
    const float c = character_;
    const int m = pending_;
    kLp_ = onePole(m == TAPE ? toneHz_ * (1.0f - 0.6f * c) : toneHz_, sr_);   // TAPE darkens with AGE
    apG_ = m == DIGITAL ? 0.6f * c : 0.0f;
    cross_ = m == PINGPONG ? c : 0.0f;
    drive_ = m == TAPE ? 1.0f + 3.0f * c : 1.0f;
    invDrive_ = 1.0f / drive_;
    wow_ = m == TAPE ? 0.003f * c : 0.0f;       // a share of the delay time (0.3% at full AGE)
    flutter_ = m == TAPE ? 2.0f * c : 0.0f;     // samples
    // LORES: the hold grows with the square of CRUSH (the top of the knob is where it gets gritty), the bits fall in a straight line
    holdInc_ = m == LORES ? 1.0f / (1.0f + (kLoresMaxHold - 1.0f) * c * c) : 1.0f;
    quant_ = m == LORES ? exp2f(1.0f - (kLoresBits - kLoresBitsDrop * c)) : 0.0f;   // the step of a signed word of that many bits, +-1 full scale
    invQuant_ = m == LORES ? 1.0f / quant_ : 0.0f;
    fade_ = kRevFadeMin + (0.5f - kRevFadeMin) * c;   // REVERSE: at 0.5 the two heads' fades are triangles that sum to one (a constant swell)
}

void FxDelay::targets(float& tl, float& tr) const {
    const float wob = mod_ * 4.0f * sinf(6.2831853f * phase_);
    const float ms = 0.001f * sr_;
    tl = (timeMs_ + wob) * ms;
    tr = (timeMs_ * (1.0f - 0.25f * spread_) - wob) * ms;
    if (wow_ > 0.0f) {
        const float w = wow_ * sinf(6.2831853f * wowPh_), f = flutter_ * sinf(6.2831853f * flPh_);
        tl += tl * w + f;
        tr += tr * w - f;
    }
    const float hi = (float)(mask_ - 4);
    tl = tl < kMinRead ? kMinRead : tl > hi ? hi : tl;
    tr = tr < kMinRead ? kMinRead : tr > hi ? hi : tr;
}

// REVERSE: one side's two heads at slice phase ph and ph + 1/2. A head at phase p sits kMinRead + 2 p len behind the writer, so it moves back
// through the ring one sample per sample while the writer moves on: the last slice, backwards. Each fades in and out over `fade` of its slice
// (trapezoids); the pair is normalised, so the level holds whatever the fade. Reads written before a model change (older than `young`) are 0.
// No interpolation: a head steps back one whole sample per sample, so its fraction only drifts while TIME glides (nearest is inaudible there).
static inline float reverseHead(const float* ring, int mask, int w, float p, float len2, float invFade, float young, float& wsum) {
    const float d = kMinRead + len2 * p;
    float g = fminf(p, 1.0f - p) * invFade;
    g = g > 1.0f ? 1.0f : g;
    wsum += g;
    const float v = ring[(w - (int)d) & mask];
    return d + 1.0f >= young ? 0.0f : g * v;
}
static inline float reverseRead(const float* ring, int mask, int w, float ph, float len, float invFade, float young) {
    float wsum = 0.0f;
    const float len2 = 2.0f * len, ph2 = ph >= 0.5f ? ph - 0.5f : ph + 0.5f;
    const float y = reverseHead(ring, mask, w, ph, len2, invFade, young, wsum) + reverseHead(ring, mask, w, ph2, len2, invFade, young, wsum);
    return y / wsum;   // >= 1: one head is always on its plateau while the other fades (fade <= half a slice)
}

template <int M>
float FxDelay::run(const float* inL, const float* inR, float* outL, float* outR, int n, float g0, float gStep) {
    float tl, tr;
    targets(tl, tr);
    const float k = 1.0f - expf(-(float)n * glide_);
    const float nl = dL_ + k * (tl - dL_), nr = dR_ + k * (tr - dR_);
    const float inv = 1.0f / (float)n, sl = (nl - dL_) * inv, sr = (nr - dR_) * inv;
    float* const rl = ringL_.data();
    float* const rr = ringR_.data();
    const int mask = mask_;
    const float size = (float)(mask + 1), fb = fbCur_, kLp = kLp_, kHp = kHp_;
    float lpL = lpL_, lpR = lpR_, hpL = hpL_, hpR = hpR_;
    // every member the loop reads, in locals: the ring writes could alias them, and the compiler would load each one again every sample
    const float apG = apG_, cross = cross_, drive = drive_, invDrive = invDrive_, dL0 = dL_, dR0 = dR_;
    float* const apl = apL_.data();
    float* const apr = apR_.data();
    const int apMask = apMask_, apLen = apLen_, fresh = fresh_;
    const float holdInc = holdInc_, quant = quant_, invQuant = invQuant_;
    float holdPh = holdPh_, holdL = holdL_, holdR = holdR_;
    // REVERSE: a head reads up to two slices back, and the ring holds that. The slice length is the block's end time (it glides slowly)
    const float revMax = 0.5f * (size - 8.0f), ll = fminf(nl, revMax), lr = fminf(nr, revMax);
    const float invFade = 1.0f / fade_, incL = 1.0f / ll, incR = 1.0f / lr;
    float revL = revPhL_, revR = revPhR_;
    int w = w_, apW = apW_;
    float peak = 0.0f, g = g0;
    for (int i = 0; i < n; ++i) {
        const float dl = dL0 + sl * (float)(i + 1), dr = dR0 + sr * (float)(i + 1);
        float yl, yr;
        if (M == REVERSE) {   // two heads per side, half a slice apart, each running backwards through the last slice (TIME long)
            const float young = fresh > 0 ? (float)(fresh + i) : 1e30f;
            revL += incL;
            revR += incR;
            revL -= revL >= 1.0f ? 1.0f : 0.0f;
            revR -= revR >= 1.0f ? 1.0f : 0.0f;
            yl = reverseRead(rl, mask, w, revL, ll, invFade, young);
            yr = reverseRead(rr, mask, w, revR, lr, invFade, young);
        } else {
            const float pl = (float)w - dl + size, pr = (float)w - dr + size;
            const int il = (int)pl, ir = (int)pr;
            const float fl = pl - (float)il, fr = pr - (float)ir;
            const float al = rl[il & mask], ar = rr[ir & mask];
            yl = al + fl * (rl[(il + 1) & mask] - al);
            yr = ar + fr * (rr[(ir + 1) & mask] - ar);
            if (fresh > 0) {   // the model just changed: what was written before it is not this model's
                const float young = (float)(fresh + i);
                if (dl + 1.0f >= young) yl = 0.0f;
                if (dr + 1.0f >= young) yr = 0.0f;
            }
        }
        if (M == LORES) {   // what comes out is crushed, and so is what goes round again: each repeat a little coarser in time
            holdPh += holdInc;
            if (holdPh >= 1.0f) {
                holdPh -= 1.0f;
                holdL = rintf(yl * invQuant) * quant;
                holdR = rintf(yr * invQuant) * quant;
            }
            yl = holdL;
            yr = holdR;
        }
        // the loop: high-pass, low-pass, then the model's character
        hpL += kHp * (yl - hpL);
        hpR += kHp * (yr - hpR);
        lpL += kLp * ((yl - hpL) - lpL);
        lpR += kLp * ((yr - hpR) - lpR);
        float vl = lpL, vr = lpR;
        float wl, wr;
        if (M == DIGITAL) {
            if (apG > 0.0f) {
                const int t = (apW - apLen) & apMask;
                const float tl0 = apl[t], tr0 = apr[t];
                const float ul = vl + apG * tl0, ur = vr + apG * tr0;
                apl[apW] = ul;
                apr[apW] = ur;
                apW = (apW + 1) & apMask;
                vl = tl0 - apG * ul;
                vr = tr0 - apG * ur;
            }
            wl = inL[i] + fb * vl;
            wr = inR[i] + fb * vr;
        } else if (M == PINGPONG) {
            const float c = cross, m = 0.5f * (inL[i] + inR[i]);
            wl = inL[i] + c * (m - inL[i]) + fb * (vl + c * (vr - vl));
            wr = inR[i] * (1.0f - c) + fb * (vr + c * (vl - vr));
        } else if (M == TAPE) {
            wl = inL[i] + fb * sat(vl * drive) * invDrive;
            wr = inR[i] + fb * sat(vr * drive) * invDrive;
        } else {   // LORES (crushed on the way out, above) and REVERSE (each repeat reversed again: forwards, backwards, forwards)
            wl = inL[i] + fb * vl;
            wr = inR[i] + fb * vr;
        }
        rl[w] = wl;
        rr[w] = wr;
        w = (w + 1) & mask;
        outL[i] = yl * g;
        outR[i] = yr * g;
        g += gStep;
        peak = fmaxf(peak, fmaxf(fabsf(yl), fabsf(yr)));
    }
    w_ = w;
    apW_ = apW;
    dL_ = nl;
    dR_ = nr;
    lpL_ = lpL; lpR_ = lpR; hpL_ = hpL; hpR_ = hpR;
    holdPh_ = holdPh; holdL_ = holdL; holdR_ = holdR;
    revPhL_ = revL; revPhR_ = revR;
    if (fresh_ > 0 && (fresh_ += n) > mask) fresh_ = 0;
    return peak;
}

float FxDelay::process(const float* inL, const float* inR, float* outL, float* outR, int n) {
    // the feedback glides (a 95% to 0% step would put a click into the loop that comes round again a delay time later): ~75 ms
    fbCur_ += 0.01f * (fb_ - fbCur_);
    const float dt = (float)n / sr_;
    phase_ += 0.55f * dt;
    if (phase_ >= 1.0f) phase_ -= 1.0f;
    if (wow_ > 0.0f) {
        wowPh_ += 0.7f * dt;
        flPh_ += 6.3f * dt;
        if (wowPh_ >= 1.0f) wowPh_ -= 1.0f;
        if (flPh_ >= 1.0f) flPh_ -= 1.0f;
    }
    // a model change: the first half of the dip fades the return out, the model changes at the bottom, the second half fades back in
    if (duck_ > 0) {
        const int total = (int)(kDuckMs * 0.001f * sr_);
        if (duck_ <= total / 2 && model_ != pending_) {
            model_ = pending_;
            fresh_ = 1;
            lpL_ = lpR_ = hpL_ = hpR_ = 0.0f;
            holdPh_ = holdL_ = holdR_ = 0.0f;
            revPhL_ = revPhR_ = 0.0f;
            for (float& v : apL_) v = 0.0f;
            for (float& v : apR_) v = 0.0f;
            voiceCharacter();
        }
        duckG_.set(duck_ > total / 2 ? 0.0f : 1.0f);
        duck_ = duck_ > n ? duck_ - n : 0;
        if (duck_ == 0 && model_ != pending_) duck_ = total;   // changed again meanwhile: another dip
    }
    // the gain is a ramp across the block: the return's and the dip's smoothers stepped once for the block (both are slow next to 64 samples)
    const float g0 = ret_.cur * duckG_.cur;
    float g1 = g0;
    if (!(ret_.held() && duckG_.held())) {
        for (int i = 0; i < n; ++i) { ret_.next(); duckG_.next(); }
        g1 = ret_.cur * duckG_.cur;
    }
    const float gStep = (g1 - g0) / (float)n;
    switch (model_) {
        case PINGPONG: return run<PINGPONG>(inL, inR, outL, outR, n, g0, gStep);
        case TAPE: return run<TAPE>(inL, inR, outL, outR, n, g0, gStep);
        case LORES: return run<LORES>(inL, inR, outL, outR, n, g0, gStep);
        case REVERSE: return run<REVERSE>(inL, inR, outL, outR, n, g0, gStep);
        default: return run<DIGITAL>(inL, inR, outL, outR, n, g0, gStep);
    }
}

void FxDelay::wake() {
    ret_.snap(ret_.tgt);   // (nothing was coming out: what changed while it slept is simply there)
    if (model_ != pending_) {   // picked while asleep: nothing is sounding, so no dip
        model_ = pending_;
        fresh_ = 1;
        duck_ = 0;
        duckG_.snap(1.0f);
        voiceCharacter();
    }
    // the set time may have changed while the lines slept (set() only stores it): the pointers go to it, not to where they were
    targets(dL_, dR_);
    fbCur_ = fb_;
}

void FxDelay::reset() {
    for (float& v : ringL_) v = 0.0f;
    for (float& v : ringR_) v = 0.0f;
    for (float& v : apL_) v = 0.0f;
    for (float& v : apR_) v = 0.0f;
    w_ = apW_ = 0;
    lpL_ = lpR_ = hpL_ = hpR_ = 0.0f;
    holdPh_ = holdL_ = holdR_ = 0.0f;
    revPhL_ = revPhR_ = 0.0f;
    fresh_ = 0;
    ret_.cur = 0.0f;
}

}  // namespace fx
