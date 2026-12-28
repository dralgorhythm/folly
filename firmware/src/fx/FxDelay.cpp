#include "fx/FxDelay.h"
#include "core/Cold.h"
#include "fx/ReadLine.h"

namespace fx {

static const float kGlideMs = 120.0f;   // a time change glides like tape; MOD and TAPE's wow need it
static const float kDuckMs = 30.0f;
static const float kSmearMs = 7.3f;
static const float kLoresMaxHold = 16.0f;
static const float kLoresBits = 16.0f, kLoresBitsDrop = 12.0f;   // 16 bits at CRUSH 0 down to 4
static const float kLoresFallMs = 60.0f;   // LORES: how fast the level its bits follow falls
// LORES: a step is at most half the echo's level, down to the ring's last bit
static const float kLoresFewest = 0.5f, kLoresQuiet = 6e-5f;
static const float kRevFadeMin = 0.05f;   // REVERSE at SWELL 0: a head fades over 5% of its slice
static const float kRevMinSlice = 16.0f;   // REVERSE: samples, the floor of the heads' sizing
static const int kPitchLine = 2048;   // PITCH: a power of two that holds its window and the read margin
// 35 ms at 44.1 kHz, long enough to keep the pitch, short enough not to smear
static constexpr float kPitchWindow = 1536.0f;
static const float kPitchSteps[] = {-12.0f, -7.0f, -5.0f, 0.0f, 5.0f, 7.0f, 12.0f};
static const int kPitchStops = (int)(sizeof(kPitchSteps) / sizeof(kPitchSteps[0]));
static_assert(sizeof(kPitchSteps) / sizeof(kPitchSteps[0]) == (size_t)kPitchStopCount,
              "INTERVAL's stops and their labels (fx/FxModels.h) must match");
static constexpr float kMinRead = 2.0f;   // the interpolation's upper neighbour is always written
// PITCH: the shifter's mean delay. Input is written this far ahead and the ring read this much nearer, so every repeat
// lands on TIME.
static const int kPitchLag = 2 + 768;   // kMinRead + kPitchWindow / 2, in whole samples
static_assert(kPitchLag == (int)kMinRead + (int)(kPitchWindow / 2.0f), "kPitchLag is the shifter's mean delay");

static float onePole(float hz, float sr) { return 1.0f - expf(-6.2831853f * hz / sr); }
static int pow2Above(int n) {
    int p = 1;
    while (p < n) p <<= 1;
    return p;
}
// TAPE's saturation: odd cubic, flat at +-1.5 in, +-1 out, unity slope at 0
static inline float sat(float x) {
    x = x > 1.5f ? 1.5f : x < -1.5f ? -1.5f : x;
    return x - 0.14814815f * x * x * x;
}

DBOY_COLD void FxDelay::prepare(float sr) {
    sr_ = sr;
    const int size = pow2Above((int)(kMaxMs * 0.001f * sr) + 64);
    ringL_.assign(size, 0);
    ringR_.assign(size, 0);
    mask_ = size - 1;
    apLen_ = (int)(kSmearMs * 0.001f * sr);
    const int ap = pow2Above(apLen_ + 1);
    apL_.assign(ap, 0.0f);
    apR_.assign(ap, 0.0f);
    apMask_ = ap - 1;
    psL_.assign(kPitchLine, 0.0f);
    psR_.assign(kPitchLine, 0.0f);
    glide_ = 1.0f / (kGlideMs * 0.001f * sr);   // per sample
    glideN_ = 0;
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
    return_ = returnLin;
    level();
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

DBOY_COLD void FxDelay::voiceCharacter() {
    const float c = character_;
    const int m = pending_;
    kLp_ = onePole(m == TAPE ? toneHz_ * (1.0f - 0.6f * c) : toneHz_, sr_);   // TAPE darkens with AGE
    apG_ = m == DIGITAL ? 0.6f * c : 0.0f;
    cross_ = m == PINGPONG ? c : 0.0f;
    drive_ = m == TAPE ? 1.0f + 3.0f * c : 1.0f;
    invDrive_ = 1.0f / drive_;
    wow_ = m == TAPE ? 0.003f * c : 0.0f;   // a share of the delay time
    flutter_ = m == TAPE ? 2.0f * c : 0.0f;
    // the hold grows with the square of CRUSH, the bits fall in a straight line
    holdInc_ = m == LORES ? 1.0f / (1.0f + (kLoresMaxHold - 1.0f) * c * c) : 1.0f;
    quant_ = m == LORES ? exp2f(1.0f - (kLoresBits - kLoresBitsDrop * c)) : 0.0f;
    // the heads' delay changes by (1 - ratio) per sample, as a share of the window
    const int stop = (int)(c * (float)(kPitchStops - 1) + 0.5f);
    psStep_ = m == PITCH ? (1.0f - exp2f(kPitchSteps[stop] / 12.0f)) / kPitchWindow : 0.0f;
    if (psStep_ != 0.0f) psLast_ = psStep_;
    fade_ = kRevFadeMin + (0.5f - kRevFadeMin) * c;   // at 0.5 the two heads' fades are triangles that sum to one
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

// REVERSE: two heads, each kMinRead + 2 pos behind the writer, so each plays its slice backwards in whole samples. A
// head takes a new length (`target`) only where it wraps, at weight zero. B's next slice is sized to wrap when A is
// half way, which keeps them half a slice apart through any TIME change. Returns how many samples follow before a head
// wraps, this one counted.
static __attribute__((noinline)) int reverseStep(FxDelay::RevSide& s, int target, float invFade) {
    if (s.lenA == 0) {
        s.lenA = s.lenB = target;
        s.posA = 0;
        s.posB = target / 2;
        s.invA = s.invB = invFade / (float)target;
    }
    if (++s.posA >= s.lenA) {
        s.posA = 0;
        s.lenA = target;
        s.invA = invFade / (float)target;
    }
    if (++s.posB >= s.lenB) {
        s.posB = 0;
        int len = s.lenA / 2 - s.posA;
        while (len < s.lenA / 4) len += s.lenA;   // at least a quarter of A's
        s.lenB = len;
        s.invB = invFade / (float)len;
    }
    const int a = s.lenA - s.posA, b = s.lenB - s.posB;
    return a < b ? a : b;
}
// head A's, `on` samples from now
static inline float reverseShare(const FxDelay::RevSide& s, int on) {
    const int a = s.posA + on, b = s.posB + on;
    const float gA = fminf(1.0f, (float)(a < s.lenA - a ? a : s.lenA - a) * s.invA);
    const float gB = fminf(1.0f, (float)(b < s.lenB - b ? b : s.lenB - b) * s.invB);
    return gA + gB > 1e-6f ? gA / (gA + gB) : 0.5f;
}
// The next m samples (at most reverseStep's count), the writer at w. The heads are left on the last. Reads older than
// `young` are silent.
static inline void reverseRead(FxDelay::RevSide& s, const int16_t* ring, int mask, int w, float young, float* y,
                               int m) {
    // straight lines but for their corners: a divide every few samples is enough where a fade is long
    const float steep = fmaxf(s.invA, s.invB);
    const int run = steep < 1.0f / 512.0f ? 32 : steep < 1.0f / 128.0f ? 8 : 1;   // samples, and a fade of 16 such runs
    float g = reverseShare(s, 0);
    for (int i = 0; i < m;) {
        const int a = (w + i - ((int)kMinRead + 2 * (s.posA + i))) & mask,
                  b = (w + i - ((int)kMinRead + 2 * (s.posB + i))) & mask;
        int k = m - i < run ? m - i : run;
        k = k <= a ? k : a + 1;   // cut at the ring's start
        k = k <= b ? k : b + 1;
        const float to = reverseShare(s, i + k), step = (to - g) / (float)k;
        const int16_t *pa = ring + a, *pb = ring + b;
        for (float *o = y + i, *const end = o + k; o < end;) {
            const float vB = (float)*pb--;
            *o++ = (vB + g * ((float)*pa-- - vB)) * (1.0f / kStore16);
            g += step;
        }
        g = to;
        i += k;
    }
    if ((float)((int)kMinRead + 1 + 2 * ((s.posA > s.posB ? s.posA : s.posB) + m)) >= young)
        for (int i = 0; i < m; ++i) {
            const float t = young + (float)i;
            const int dA = (int)kMinRead + 2 * (s.posA + i), dB = (int)kMinRead + 2 * (s.posB + i);
            const bool oldA = (float)dA + 1.0f >= t, oldB = (float)dB + 1.0f >= t;
            if (oldA || oldB) {
                const float g = reverseShare(s, i);
                y[i] = (oldA ? 0.0f : g * load16(ring[(w + i - dA) & mask])) +
                    (oldB ? 0.0f : (1.0f - g) * load16(ring[(w + i - dB) & mask]));
            }
        }
    s.posA += m - 1;
    s.posB += m - 1;
}

// PITCH: each head reads kMinRead + ph x window behind the writer; ph moves by psStep_ a sample, which shifts the
// pitch. Head two is half a window on; the triangle gains sum to one.
static inline void pitchRead(const float* lineL, const float* lineR, int w, float ph, float& yl, float& yr) {
    constexpr int mask = kPitchLine - 1;
    const float ph2 = ph >= 0.5f ? ph - 0.5f : ph + 0.5f;
    const float g1 = 1.0f - fabsf(2.0f * ph - 1.0f);
    const float p1 = (float)(w + kPitchLine) - (kMinRead + ph * kPitchWindow),
                p2 = (float)(w + kPitchLine) - (kMinRead + ph2 * kPitchWindow);
    const int i1 = (int)p1, i2 = (int)p2;
    const float f1 = p1 - (float)i1, f2 = p2 - (float)i2;
    const int i1a = i1 & mask, i1b = (i1 + 1) & mask, i2a = i2 & mask, i2b = (i2 + 1) & mask;
    const float l1 = lineL[i1a] + f1 * (lineL[i1b] - lineL[i1a]), l2 = lineL[i2a] + f2 * (lineL[i2b] - lineL[i2a]);
    const float r1 = lineR[i1a] + f1 * (lineR[i1b] - lineR[i1a]), r2 = lineR[i2a] + f2 * (lineR[i2b] - lineR[i2a]);
    yl = l2 + g1 * (l1 - l2);
    yr = r2 + g1 * (r1 - r2);
}

// Both echoes, `d` samples back and moving by `s` a sample. Older than `young` samples is another model's: silent.
struct Back {
    float d, s;
};
static __attribute__((noinline)) void readSides(const int16_t* rl, const int16_t* rr, int mask, int w, Back l, Back r,
                                                float young, float (*ys)[32], int m) {
    readLine16(rl, mask, w, l.d, l.s, ys[0], m);
    readLine16(rr, mask, w, r.d, r.s, ys[1], m);
    if (fmaxf(l.d, r.d) + (fmaxf(fabsf(l.s), fabsf(r.s)) + 1.0f) * (float)m < young) return;
    for (int j = 0; j < m; ++j) {
        if (l.d + l.s * (float)j + 1.0f >= young + (float)j) ys[0][j] = 0.0f;
        if (r.d + r.s * (float)j + 1.0f >= young + (float)j) ys[1][j] = 0.0f;
    }
}

// One copy for all six models. A piece reads nothing it wrote, so the stages can follow each other. The outputs must
// not be the inputs.
__attribute__((noinline)) float FxDelay::run(const float* inL, const float* inR, float* outL, float* outR, int n,
                                             float g0, float gStep) {
    const int M = model_;
    float tl, tr;
    targets(tl, tr);
    if (n != glideN_) {
        glideN_ = n;
        glideK_ = 1.0f - expf(-(float)n * glide_);
    }
    const float k = glideK_;
    const float nl = dL_ + k * (tl - dL_), nr = dR_ + k * (tr - dR_);
    // its input was written that far ahead
    const float lag = M == PITCH ? (float)kPitchLag : 0.0f;
    const float aL = M == PITCH ? fmaxf(dL_ - lag, kMinRead) : dL_, aR = M == PITCH ? fmaxf(dR_ - lag, kMinRead) : dR_;
    const float bL = M == PITCH ? fmaxf(nl - lag, kMinRead) : nl, bR = M == PITCH ? fmaxf(nr - lag, kMinRead) : nr;
    const float inv = 1.0f / (float)n, sl = (bL - aL) * inv, sr = (bR - aR) * inv;
    int16_t* const rl = ringL_.data();
    int16_t* const rr = ringR_.data();
    const int mask = mask_;
    const float fb = fbCur_, kLp = kLp_, kHp = kHp_;
    float lpL = lpL_, lpR = lpR_, hpL = hpL_, hpR = hpR_;
    // Locals: the ring writes could alias the members, and each would be loaded again every sample.
    const float apG = apG_, cross = cross_, drive = drive_, invDrive = invDrive_, dL0 = aL, dR0 = aR;
    float* const apl = apL_.data();
    float* const apr = apR_.data();
    const int apMask = apMask_, apLen = apLen_, fresh = fresh_;
    // 0 while the dip takes LORES out for another model
    const float holdInc = holdInc_, quant = fmaxf(quant_, kLoresFewest * kLoresQuiet);
    // CRUSH's step, but never so coarse that a quiet echo rounds to nothing
    float crushLvl =
        M == LORES ? fmaxf(crushLvl_ * (1.0f - (float)n / (kLoresFallMs * 0.001f * sr_)), kLoresQuiet) : 0.0f;
    float step = fminf(quant, kLoresFewest * crushLvl), invStep = M == LORES ? 1.0f / step : 0.0f;
    float holdPh = holdPh_, holdL = holdL_, holdR = holdR_;
    // REVERSE reads up to two slices back and B's can be 1.25 of A's: the ring holds 2.5
    const float revMax = ((float)(mask + 1) - 8.0f) * 0.4f, invFade = 1.0f / fade_;
    // the sizing divides by a slice and takes a quarter of one
    const int revTL = (int)fminf(fmaxf(nl, kRevMinSlice), revMax), revTR = (int)fminf(fmaxf(nr, kRevMinSlice), revMax);
    float* const psl = psL_.data();
    float* const psr = psR_.data();
    // INTERVAL 0 with the heads mid-window would leave a comb: they run on at the last step to their wrap, then park.
    const bool park = psStep_ == 0.0f;
    // PITCH: for kPitchLag samples after a model change the ring here holds another model's input: write, don't add
    const int staleEnd = fresh > 0 && fresh <= kPitchLag ? kPitchLag + 1 - fresh : 0;
    float psPh = psPh_;
    float psStep = park ? (psPh == 0.0f ? 0.0f : psLast_) : psStep_;
    int psW = psW_;
    int w = w_, apW = apW_;
    float peak = 0.0f, g = g0;
    // All a piece reads is written, no REVERSE head wraps in it and it does not cross the ring's end
    constexpr int kPiece = 32;   // the audio block
    const float nearest = fminf(fminf(aL, bL), fminf(aR, bR));
    const int most = M == REVERSE || nearest > (float)(kPiece + 1) ? kPiece : (int)nearest - 1;
    float ys[2][kPiece], vs[2][kPiece];   // left, right: what is read, and what goes round again
    for (int i0 = 0; i0 < n;) {
        int m = n - i0 < most ? n - i0 : most;
        if (mask + 1 - w < m) m = mask + 1 - w;
        const float young = fresh > 0 ? (float)(fresh + i0) : 1e30f;
        if (M == REVERSE) {
            const int l = reverseStep(revL_, revTL, invFade), r = reverseStep(revR_, revTR, invFade);
            m = l < m ? l : m;
            m = r < m ? r : m;
            reverseRead(revL_, rl, mask, w, young, ys[0], m);
            reverseRead(revR_, rr, mask, w, young, ys[1], m);
        } else {
            // PITCH: the distances are already kPitchLag nearer, so its cells are the lag older
            const float dl = dL0 + sl * (float)(i0 + 1), dr = dR0 + sr * (float)(i0 + 1);
            readSides(rl, rr, mask, w, {dl, sl}, {dr, sr}, young - lag, ys, m);
        }
        const float *const xl = inL + i0, *const xr = inR + i0;
        float *const ol = outL + i0, *const oR = outR + i0;
        int16_t *const tl16 = rl + w, *const tr16 = rr + w;
        if (M == LORES)
            for (int i = 0; i < m; ++i) {
                holdPh += holdInc;
                if (holdPh >= 1.0f) {
                    holdPh -= 1.0f;
                    const float yl = ys[0][i], yr = ys[1][i], a = fmaxf(fabsf(yl), fabsf(yr));
                    if (a > crushLvl) {
                        crushLvl = a;
                        if (step < quant) {
                            step = fminf(quant, kLoresFewest * a);
                            invStep = 1.0f / step;
                        }
                    }
                    holdL = rintf(yl * invStep) * step;
                    holdR = rintf(yr * invStep) * step;
                }
                ys[0][i] = holdL;
                ys[1][i] = holdR;
            }
        for (int i = 0; i < m; ++i) {
            const float yl = ys[0][i], yr = ys[1][i];
            hpL += kHp * (yl - hpL);
            hpR += kHp * (yr - hpR);
            lpL += kLp * ((yl - hpL) - lpL);
            lpR += kLp * ((yr - hpR) - lpR);
            vs[0][i] = lpL;
            vs[1][i] = lpR;
            ol[i] = yl * g;
            oR[i] = yr * g;
            g += gStep;
            peak = fmaxf(peak, fmaxf(fabsf(yl), fabsf(yr)));
        }
        if (M == PITCH) {
            for (int i = 0; i < m; ++i) {
                float wl, wr;
                psl[psW] = vs[0][i];
                psr[psW] = vs[1][i];
                psPh += psStep;
                if (psPh < 0.0f || psPh >= 1.0f) {   // head one's gain is zero here
                    psPh += psPh < 0.0f ? 1.0f : -1.0f;
                    if (park) psPh = psStep = 0.0f;
                }
                pitchRead(psl, psr, psW, psPh, wl, wr);
                wl *= fb;
                wr *= fb;
                psW = (psW + 1) & (kPitchLine - 1);
                // The feedback adds to the input written here kPitchLag ago, unless another model wrote it.
                rl[(w + i + kPitchLag) & mask] = store16(xl[i]);
                rr[(w + i + kPitchLag) & mask] = store16(xr[i]);
                if (i0 + i < staleEnd) {
                    tl16[i] = store16(wl);
                    tr16[i] = store16(wr);
                } else {
                    tl16[i] = store16(load16(tl16[i]) + wl);
                    tr16[i] = store16(load16(tr16[i]) + wr);
                }
            }
        } else if (M == PINGPONG) {
            for (int i = 0; i < m; ++i) {
                const float vl = vs[0][i], vr = vs[1][i], c = cross, mid = 0.5f * (xl[i] + xr[i]);
                tl16[i] = store16(xl[i] + c * (mid - xl[i]) + fb * (vl + c * (vr - vl)));
                tr16[i] = store16(xr[i] * (1.0f - c) + fb * (vr + c * (vl - vr)));
            }
        } else if (M == TAPE) {
            for (int i = 0; i < m; ++i) {
                tl16[i] = store16(xl[i] + fb * sat(vs[0][i] * drive) * invDrive);
                tr16[i] = store16(xr[i] + fb * sat(vs[1][i] * drive) * invDrive);
            }
        } else {   // DIGITAL, LORES (crushed above) and REVERSE
            if (M == DIGITAL && apG > 0.0f)
                for (int i = 0; i < m; ++i) {
                    const int t = (apW - apLen) & apMask;
                    const float tl0 = apl[t], tr0 = apr[t];
                    const float ul = vs[0][i] + apG * tl0, ur = vs[1][i] + apG * tr0;
                    apl[apW] = ul;
                    apr[apW] = ur;
                    apW = (apW + 1) & apMask;
                    vs[0][i] = tl0 - apG * ul;
                    vs[1][i] = tr0 - apG * ur;
                }
            for (int i = 0; i < m; ++i) {
                tl16[i] = store16(xl[i] + fb * vs[0][i]);
                tr16[i] = store16(xr[i] + fb * vs[1][i]);
            }
        }
        w = (w + m) & mask;
        i0 += m;
    }
    w_ = w;
    apW_ = apW;
    dL_ = nl;
    dR_ = nr;
    lpL_ = lpL;
    lpR_ = lpR;
    hpL_ = hpL;
    hpR_ = hpR;
    holdPh_ = holdPh;
    holdL_ = holdL;
    holdR_ = holdR;
    crushLvl_ = crushLvl;
    psPh_ = psPh;
    psW_ = psW;
    if (fresh_ > 0 && (fresh_ += n) > mask) fresh_ = 0;
    return peak;
}

float FxDelay::process(const float* inL, const float* inR, float* outL, float* outR, int n) {
    // a step would click in the loop and come round again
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
    // the model changes at the bottom of the dip
    if (duck_ > 0) {
        const int total = (int)(kDuckMs * 0.001f * sr_);
        if (duck_ <= total / 2 && model_ != pending_) {
            model_ = pending_;
            level();
            ret_.snap(ret_.tgt);   // silent here
            fresh_ = 1;
            lpL_ = lpR_ = hpL_ = hpR_ = 0.0f;
            holdPh_ = holdL_ = holdR_ = crushLvl_ = 0.0f;
            revL_ = revR_ = RevSide{};
            for (float& v : psL_) v = 0.0f;
            for (float& v : psR_) v = 0.0f;
            psPh_ = 0.0f;
            for (float& v : apL_) v = 0.0f;
            for (float& v : apR_) v = 0.0f;
            voiceCharacter();
        }
        duckG_.set(duck_ > total / 2 ? 0.0f : 1.0f);
        duck_ = duck_ > n ? duck_ - n : 0;
        if (duck_ == 0 && model_ != pending_) duck_ = total;
    }
    const float g0 = ret_.cur * duckG_.cur;
    const float g1 = ret_.advance(n) * duckG_.advance(n);
    const float gStep = (g1 - g0) / (float)n;
    return run(inL, inR, outL, outR, n, g0, gStep);
}

void FxDelay::wake() {
    if (model_ != pending_) {   // picked while asleep: no dip
        model_ = pending_;
        fresh_ = 1;
        duck_ = 0;
        duckG_.snap(1.0f);
        voiceCharacter();
    }
    level();
    ret_.snap(ret_.tgt);
    // set() only stores the time: the pointers go to it
    targets(dL_, dR_);
    fbCur_ = fb_;
}

void FxDelay::reset() {
    for (int16_t& v : ringL_) v = 0;
    for (int16_t& v : ringR_) v = 0;
    for (float& v : apL_) v = 0.0f;
    for (float& v : apR_) v = 0.0f;
    w_ = apW_ = 0;
    lpL_ = lpR_ = hpL_ = hpR_ = 0.0f;
    holdPh_ = holdL_ = holdR_ = crushLvl_ = 0.0f;
    revL_ = revR_ = RevSide{};
    for (float& v : psL_) v = 0.0f;
    for (float& v : psR_) v = 0.0f;
    psPh_ = 0.0f;
    psW_ = 0;
    fresh_ = 0;
    ret_.jump(0.0f);
}

}   // namespace fx
