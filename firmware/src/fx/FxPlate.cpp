#include "fx/FxPlate.h"

#include <math.h>

namespace fx {

// Dattorro's plate (J. Audio Eng. Soc. 1997) at 44.1 kHz: his input allpasses x 1.48 (lines 0-3), then a loop of our own: 4-6 arm A (allpass,
// allpass, delay), 7-9 arm B, 10 the pre-delay (its length is set apart). The loop's allpasses are short on purpose. An allpass holds the
// frequencies it resonates at up to 4x as long as it is, so they go round the loop less often and outlive the rest: with one of 4,436 samples
// here the tail rang every 119 ms (PLATE) and 40 ms (ROOM) and sagged. Lengths, gain and taps are from a search at equal tail length
// (docs/manifest/2026-12-22-plate-loop.md); tests/fx/fx_tails.cpp holds the result.
static const float kLen[] = {210, 158, 561, 410, 841, 934, 7986, 1011, 1000, 8445};
static const float kSizeMax = 1.5f;                       // PLATE spans 0.7..1.5 of the table (the HALL's SIZE range); ROOM 0.25..0.5, times grow_
static const float kPreMaxMs = 200.0f;
static const float kEarlyMs[2][3] = {{7.1f, 17.3f, 31.9f}, {11.3f, 23.9f, 41.0f}};   // ROOM's first reflections, left and right
static const float kEarlyGain[3] = {0.9f, 0.6f, 0.4f};
static const float kEarlyMax = 4.0f;                      // EARLY at 100%: over the tail, by the square so that the turn is even to the ear
static const float kModMax = 40.0f;                       // samples of arm A's modulated read at MOD 100 (ROOM: two thirds)
static const float kArmAp = 0.55f;                        // the loop's allpasses ("decay diffusion")
// DECAY's seconds to the loop's: tails as long as they were with the old loop, whose allpasses stretched them by a third and let none die in
// less than about 1.9 passes (PLATE: 1.5 s, so DECAY did nothing under 0.8 s). The floor is softer now, and the knob works to its bottom
static const float kDecayScale = 1.33f, kDecayPasses = 1.9f;
// ROOM grows with DECAY, by its root from this many seconds up to twice the size at 5 s: so few echoes as a small room has, left to ring for long,
// come round as a pattern (0.35 at 2.5 s and up, where PLATE has 0.24). A short room is the size SIZE says
static const float kGrowFrom = 1.25f, kGrowMost = 2.0f, kGrowSteps = 32.0f;
static constexpr int kInputAps = 4;   // count-ok: Dattorro's input diffusers, lines 0-3
static const float kInGain = 0.44f, kOutGain = 0.55f;     // level-matched to the HALL (tail RMS 0.4-2.4 s after a clap, same send and return)
static const float kCloudIn = 0.75f;                      // CLOUD's input allpasses: Dattorro's most diffuse, fixed (CHARACTER is the shimmer)
static const float kCloudOut = 1.12f;                     // CLOUD's return over the plate's: level-matched to PLATE (tail RMS after a clap)
static const float kShimmerMax = 0.7f;                    // SHIMMER 100: 70% of arm B's feedback comes through the shifter

// arm A's modulated read swings over the last kSwing samples of line 9 (MOD at most kModMax either way, and the margins flatScan keeps)
static constexpr int kSwing = 2 * 40 + 8;   // count-ok: 2 * kModMax + 8
static constexpr int kArmALine = 9;         // count-ok: the line arm A reads (arm B's delay)
// the output taps: {line, thousandths of its length}, left then right. A line has at most one tap a side
static constexpr int kTapAt[2][4][2] = {{{6, 418}, {5, 500}, {7, 696}, {9, 569}}, {{9, 702}, {8, 500}, {4, 600}, {6, 200}}};   // count-ok: two sides, four pairs
static int tapOf(int len, int thousandths) { return len * thousandths / 1000; }

static int pow2Above(int n) { int p = 1; while (p < n) p <<= 1; return p; }
static float onePole(float hz, float sr) { return 1.0f - expf(-6.2831853f * hz / sr); }

void FxPlate::prepare(float sr) {
    sr_ = sr;
    const float k = sr / 44100.0f;
    int b = 0;
    for (int i = 0; i < kLines - 1; ++i) {
        base_[i] = b;
        b += (int)(kLen[i] * kSizeMax * k) + 4 + (i == 9 ? (int)kModMax + 4 : 0);
    }
    base_[kLines - 1] = b;
    b += (int)((kPreMaxMs + kEarlyMs[1][2]) * 0.001f * sr) + 4;
    shiftBase_ = b;   // CLOUD's shifter line, after the pre-delay
    b += kShiftWindow + 4;
    for (int k = 0; k < kStandIns; ++k) {   // the moving line's stand-ins (glideSize), in what the ring has spare
        b += kGlideBlock;   // written a block ahead, so each needs that much room below its head too
        standIn_[k] = b;
        b += k == TAIL ? kSwing + 4 : 4;
    }
    ring_.assign((size_t)pow2Above(b), 0.0f);
    mask_ = (int)ring_.size() - 1;
    const float w = 6.2831853f * 0.5f * 32.0f / sr;   // a 0.5 Hz LFO stepped every 32 samples
    lfoC_ = cosf(w);
    lfoS_ = sinf(w);
    applySize();
    reset();
}

void FxPlate::set(float size01, float decaySec, float dampHz, float preMs, float mod01, float lowCutHz, float character01) {
    size01_ = size01;
    freeze_ = decaySec <= 0.0f;
    decay_ = decaySec;
    preMs_ = preMs < 0.0f ? 0.0f : preMs > kPreMaxMs ? kPreMaxMs : preMs;
    character_ = character01;
    if (!freeze_) {   // (held, the lines stay where they are)
        const float g = sqrtf(decaySec / kGrowFrom);
        grow_ = g <= 1.0f ? 1.0f : g >= kGrowMost ? kGrowMost : (float)(int)(g * kGrowSteps) / kGrowSteps;
    }
    kLp_ = freeze_ ? 1.0f : onePole(dampHz, sr_);   // (1: the damping passes everything)
    kHp_ = onePole(lowCutHz, sr_);
    depth_ = mod01 * kModMax * (layout_ == ROOM ? 0.66f : 1.0f);
    voice();
}

int FxPlate::lineAt(int i, float size01) const {
    const float s = (layout_ == ROOM ? grow_ * (0.25f + 0.25f * size01) : layout_ == CLOUD ? 1.0f + 0.5f * size01 : 0.7f + 0.8f * size01) * (sr_ / 44100.0f);
    return (int)(kLen[i] * s) < 2 ? 2 : (int)(kLen[i] * s);
}

void FxPlate::applySize() {
    for (int i = 0; i < kLines - 1; ++i) len_[i] = tgt_[i] = lineAt(i, size01_);
    gliding_ = false;
    moving_ = -1;
    grown_ = grow_;
    voice();
}

void FxPlate::glideSize() {
    for (int i = 0; i < kLines - 1; ++i) tgt_[i] = lineAt(i, size01_);
    grown_ = grow_;
    gliding_ = true;   // (process finds the lines to move, and ends the glide when there are none)
    voice();
}

void FxPlate::sources(int i, int* at) const {
    at[TAIL] = base_[i] + len_[i] - (i == kArmALine ? kSwing : 1);   // (arm A's line: the near end of the read's swing)
    at[TAP_L] = at[TAP_R] = -1;
    for (int side = 0; side < 2; ++side)   // count-ok: left, right
        for (const auto& t : kTapAt[side]) if (t[0] == i) at[TAP_L + side] = base_[i] + tapOf(len_[i], t[1]);
}

// the next line that is not at its length starts its fade; with none left the glide is over
void FxPlate::startLine() {
    moving_ = -1;
    for (int k = 0; k < kLines - 1; ++k) {
        const int i = next_;
        next_ = next_ + 1 < kLines - 1 ? next_ + 1 : 0;
        if (len_[i] == tgt_[i]) continue;
        sources(i, from_);
        len_[i] = tgt_[i];
        sources(i, to_);
        moving_ = i;
        fadePos_ = 0;
        // arm A's swing reaches back over what the stand-in would have held: the line as it was
        if (i == kArmALine)
            for (int d = 0; d < kSwing + 4; ++d) ring_[(size_t)((wp_ + standIn_[TAIL] + d) & mask_)] = ring_[(size_t)((wp_ + from_[TAIL] + d) & mask_)];
        break;
    }
    gliding_ = moving_ >= 0;
    if (!gliding_) kRt_ = kRtTo_;
    offsets();
}

// the stand-ins for the next n samples, written ahead (n is under the shortest read, so all of it has been written). Sample s reads w1 - s on
void FxPlate::glide(int n) {
    float* const r = ring_.data();
    const int mask = mask_, w1 = wp_ - 1;
    for (int k = 0; k < kStandIns; ++k) {
        if (from_[k] < 0) continue;
        const int out = w1 + standIn_[k], a = w1 + from_[k], b = w1 + to_[k];
        for (int s = 0; s < n; ++s) {
            const int pos = fadePos_ + s;
            const float g = pos < kFade ? (float)pos * (1.0f / kFade) : 1.0f;   // straight, not equal power: it can never add energy to the loop
            const float x = r[(a - s) & mask];
            r[(out - s) & mask] = x + g * (r[(b - s) & mask] - x);
        }
    }
    fadePos_ += n;
    kRt_ += 0.05f * (kRtTo_ - kRt_);
}

void FxPlate::voice() {
    // a pass round the loop is both arms: krt twice. -60 dB after DECAY seconds
    float loop = 0.0f;
    for (int i = 4; i < kLines - 1; ++i) loop += (float)tgt_[i];
    const float pass = loop / sr_, d = kDecayScale * decay_, least = kDecayPasses * pass;
    kRtTo_ = powf(10.0f, -3.0f * pass / (2.0f * sqrtf(d * d + least * least)));
    if (kRtTo_ > 0.98f) kRtTo_ = 0.98f;
    if (!gliding_ && !resized()) kRt_ = kRtTo_;   // (about to glide: it eases there with the lines)
    if (freeze_) kRt_ = kRtTo_ = 1.0f;   // lossless: the allpasses keep the energy (FxReverb stops the modulation, so the read is whole samples)
    kIn_ = layout_ == PLATE ? 0.45f + 0.35f * character_ : layout_ == CLOUD ? kCloudIn : 0.7f;
    out_ = layout_ == CLOUD ? kOutGain * kCloudOut : kOutGain;
    shimmer_ = layout_ == CLOUD && !freeze_ ? kShimmerMax * character_ : 0.0f;   // frozen, the cloud holds where it is
    early_ = layout_ == ROOM ? kEarlyMax * character_ * character_ : 0.0f;
    pre_ = (int)(preMs_ * 0.001f * sr_);
    offsets();
}

void FxPlate::offsets() {
    for (int i = 0; i < kLines - 1; ++i) {
        head_[i] = base_[i];
        tail_[i] = base_[i] + len_[i] - 1;
    }
    head_[kLines - 1] = base_[kLines - 1];
    // arm A's read is modulated around a centre far enough from both ends of its line
    modCentre_ = (float)(len_[9] - 2) - depth_ - 1.0f;
    if (modCentre_ < depth_ + 1.0f) modCentre_ = depth_ + 1.0f;
    modBase_ = base_[kArmALine];
    cross_ = (int)(modCentre_ - depth_) - 2;   // arm A's lowest read of line 9, back from its head (two spare: the LFO may drift a hair past 1)
    for (int k = 0; k < kTaps; ++k) {
        tapL_[k] = kTapAt[0][k][0] == moving_ ? standIn_[TAP_L] : base_[kTapAt[0][k][0]] + tapOf(len_[kTapAt[0][k][0]], kTapAt[0][k][1]);
        tapR_[k] = kTapAt[1][k][0] == moving_ ? standIn_[TAP_R] : base_[kTapAt[1][k][0]] + tapOf(len_[kTapAt[1][k][0]], kTapAt[1][k][1]);
    }
    if (moving_ == kArmALine) {
        modBase_ = standIn_[TAIL];
        modCentre_ -= (float)(len_[kArmALine] - kSwing);   // the same place, counted from the near end of the swing
    } else if (moving_ >= 0) tail_[moving_] = standIn_[TAIL];
    for (int k = 0; k < kEarly; ++k) {
        earlyL_[k] = base_[kLines - 1] + pre_ + (int)(kEarlyMs[0][k] * 0.001f * sr_);
        earlyR_[k] = base_[kLines - 1] + pre_ + (int)(kEarlyMs[1][k] * 0.001f * sr_);
    }
    int n = 0;
    for (int i = 0; i < kLines - 1; ++i) stream_[n++] = tail_[i];
    stream_[n++] = head_[kLines - 1] + pre_;
    for (int k = 0; k < kTaps; ++k) { stream_[n++] = tapL_[k]; stream_[n++] = tapR_[k]; }
    if (early_ > 0.0f) for (int k = 0; k < kEarly; ++k) { stream_[n++] = earlyL_[k]; stream_[n++] = earlyR_[k]; }
    stream_[n++] = modBase_ + (int)(modCentre_ - depth_);   // arm A's modulated read: both ends of its swing
    stream_[n++] = modBase_ + (int)(modCentre_ + depth_) + 1;
    nStreams_ = n;
    flatLeft_ = 0;   // the streams moved: scan again
}

int FxPlate::flatScan() const {
    const int w1 = wp_ - 1;
    // the block reads (w1 + off) & mask - s for s = 0..n-1 (plus up to span above, for arm A's swing): it stays inside the ring while that
    // first index is at least n - 1 and the span fits above it. So a stream has its first index + 1 samples left, if its span fits
    int left = mask_ + 1;
    auto room = [&](int off, int span) { const int a = (w1 + off) & mask_; if (a + span > mask_) left = 0; else if (a + 1 < left) left = a + 1; };
    for (int k = 0; k < nStreams_ - 2; ++k) room(stream_[k], 0);
    for (int i = 0; i < kLines; ++i) room(head_[i], 0);
    // arm A's swing, read whole: no wrap between its ends either (two samples spare each side: the LFO's rotation may drift a hair past 1)
    const int lo = stream_[nStreams_ - 2] - 2, hi = stream_[nStreams_ - 1] + 2;
    room(lo, hi - lo);
    return left;
}

bool FxPlate::flat(int n) {
    if (!flatOn_) return false;
    if (flatLeft_ < n) flatLeft_ = flatScan();   // (near the end: a scan a block until every stream is past it)
    return flatLeft_ >= n;
}

void FxPlate::process(const float* in, float* outL, float* outR, int n, float scale) {
    while (gliding_ && n > 0) {   // a turn of SIZE is under way: short blocks, the moving line's stand-ins written ahead of each
        if (moving_ < 0 || fadePos_ >= kFade + (moving_ == kArmALine ? kSwing + 4 : 0)) startLine();   // (arm A's swing is all new only then)
        if (!gliding_) break;
        const int m = n < kGlideBlock ? n : kGlideBlock;
        glide(m);
        block(in, outL, outR, m, scale);
        in += m;
        outL += m;
        outR += m;
        n -= m;
    }
    if (n > 0) block(in, outL, outR, n, scale);
}

void FxPlate::block(const float* in, float* outL, float* outR, int n, float scale) {
    const bool shift = shimmer_ > 0.0f;
    if (n <= kStageMax && n <= cross_ && flat(n)) {
        if (shift) staged<true>(in, outL, outR, n, kInGain * scale);
        else staged<false>(in, outL, outR, n, kInGain * scale);
    } else if (shift) run<true>(in, outL, outR, n, kInGain * scale);
    else run<false>(in, outL, outR, n, kInGain * scale);
    flatLeft_ -= n;   // every stream moved n down
}

template <bool kShift>
void FxPlate::staged(const float* in, float* outL, float* outR, int n, float inGain) {
    float* const r = ring_.data();
    const int mask = mask_, w1 = wp_ - 1;
    // each stream's address at sample 0; sample s is s below it (the write head moves down one a sample and nothing wraps: flat())
    auto P = [&](int off) { return r + ((w1 + off) & mask); };
    float xs[kStageMax];
    {   // the input: low cut, the pre-delay
        const float kHp = kHp_;
        float hp = hp_;
        float* const pw = P(head_[kLines - 1]);
        const float* const pr = P(head_[kLines - 1] + pre_);
        for (int s = 0; s < n; ++s) {
            float x = inGain * in[s];
            hp += kHp * (x - hp);
            x -= hp;
            pw[-s] = x;
            xs[s] = pr[-s];
        }
        hp_ = hp;
    }
    {   // the input allpasses: lines 0-1 at kIn, 2-3 at kIn2
        static_assert(kInputAps == 4, "the input allpasses below are written out for four");   // count-ok: Dattorro's four
        const float kIn = kIn_, kIn2 = 0.833f * kIn_;
        float *const h0 = P(head_[0]), *const h1 = P(head_[1]), *const h2 = P(head_[2]), *const h3 = P(head_[3]);
        const float *const t0 = P(tail_[0]), *const t1 = P(tail_[1]), *const t2 = P(tail_[2]), *const t3 = P(tail_[3]);
        for (int s = 0; s < n; ++s) {
            float x = xs[s];
            { const float t = t0[-s]; const float v = x + kIn * t; h0[-s] = v; x = t - kIn * v; }
            { const float t = t1[-s]; const float v = x + kIn * t; h1[-s] = v; x = t - kIn * v; }
            { const float t = t2[-s]; const float v = x + kIn2 * t; h2[-s] = v; x = t - kIn2 * v; }
            { const float t = t3[-s]; const float v = x + kIn2 * t; h3[-s] = v; x = t - kIn2 * v; }
            xs[s] = x;
        }
    }
    const float kRt = kRt_, kLp = kLp_;
    {   // arm A: from arm B's end (modulated), damped, two allpasses, its delay
        const float depth = depth_, centre = modCentre_, lfoC = lfoC_, lfoS = lfoS_;
        float lp1 = lp1_, lfoU = lfoU_, lfoV = lfoV_;
        int step = lfoStep_;
        // arm A's swing on line 9, from its lowest read (flat() checked the swing as one piece, not against the line's head)
        const int rLo = stream_[nStreams_ - 2] - modBase_;
        const float* const m = P(modBase_ + rLo) - rLo;
        float *const h4 = P(head_[4]), *const h5 = P(head_[5]), *const h6 = P(head_[6]);
        const float *const t4 = P(tail_[4]), *const t5 = P(tail_[5]);
        for (int s = 0; s < n; ++s) {
            if (++step >= 32) {
                step = 0;
                const float u = lfoU;
                lfoU = lfoC * u - lfoS * lfoV;
                lfoV = lfoS * u + lfoC * lfoV;
            }
            const float rp = centre + depth * lfoU;
            const int ri = (int)rp;
            const float rf = rp - (float)ri;
            const float m0 = m[ri - s], m1 = m[ri + 1 - s];
            float a = xs[s] + kRt * (m0 + rf * (m1 - m0));
            lp1 += kLp * (a - lp1);
            a = lp1;
            { const float t = t4[-s]; const float v = a - kArmAp * t; h4[-s] = v; a = t + kArmAp * v; }
            { const float t = t5[-s]; const float v = a + kArmAp * t; h5[-s] = v; a = t - kArmAp * v; }
            h6[-s] = a;
        }
        lp1_ = lp1; lfoU_ = lfoU; lfoV_ = lfoV; lfoStep_ = step;
    }
    {   // arm B: from arm A's end; CLOUD swaps part of it for the same signal an octave up (its own window, masked: it may wrap)
        float lp2 = lp2_;
        const float shimmer = shimmer_;
        const int shiftBase = shiftBase_;
        int ph = shiftPh_;
        const float* const t6 = P(tail_[6]);
        float *const h7 = P(head_[7]), *const h8 = P(head_[8]), *const h9 = P(head_[9]);
        const float *const t7 = P(tail_[7]), *const t8 = P(tail_[8]);
        for (int s = 0; s < n; ++s) {
            float fb = t6[-s];
            if (kShift) {
                const int wp = (w1 - s) & mask;
                auto at = [&](int off) -> float& { return r[(wp + off) & mask]; };
                at(shiftBase) = fb;
                ph = (ph + 1) & (kShiftWindow - 1);
                const int phB = (ph + kShiftWindow / 2) & (kShiftWindow - 1);
                const float fa = (float)ph * (2.0f / kShiftWindow), gA = fa < 1.0f ? fa : 2.0f - fa;
                const float up = gA * at(shiftBase + kShiftWindow - ph) + (1.0f - gA) * at(shiftBase + kShiftWindow - phB);
                fb += shimmer * (up - fb);
            }
            float b = xs[s] + kRt * fb;
            lp2 += kLp * (b - lp2);
            b = lp2;
            { const float t = t7[-s]; const float v = b + kArmAp * t; h7[-s] = v; b = t - kArmAp * v; }
            { const float t = t8[-s]; const float v = b - kArmAp * t; h8[-s] = v; b = t + kArmAp * v; }
            h9[-s] = b;
        }
        lp2_ = lp2; shiftPh_ = ph;
    }
    {   // the output taps, and ROOM's early reflections off the pre-delay
        const float og = out_, early = early_;
        const float *const l0 = P(tapL_[0]), *const l1 = P(tapL_[1]), *const l2 = P(tapL_[2]), *const l3 = P(tapL_[3]);
        const float *const r0 = P(tapR_[0]), *const r1 = P(tapR_[1]), *const r2 = P(tapR_[2]), *const r3 = P(tapR_[3]);
        if (early > 0.0f) {
            const float* el[kEarly];
            const float* er[kEarly];
            for (int k = 0; k < kEarly; ++k) { el[k] = P(earlyL_[k]); er[k] = P(earlyR_[k]); }
            for (int s = 0; s < n; ++s) {
                float eL = 0.0f, eR = 0.0f;
                for (int k = 0; k < kEarly; ++k) {
                    eL += kEarlyGain[k] * el[k][-s];
                    eR += kEarlyGain[k] * er[k][-s];
                }
                eL *= early;
                eR *= early;
                outL[s] = og * (l0[-s] + l1[-s] - l2[-s] + l3[-s]) + eL;
                outR[s] = og * (r0[-s] + r1[-s] - r2[-s] + r3[-s]) + eR;
            }
        } else {
            for (int s = 0; s < n; ++s) {
                outL[s] = og * (l0[-s] + l1[-s] - l2[-s] + l3[-s]) + 0.0f;
                outR[s] = og * (r0[-s] + r1[-s] - r2[-s] + r3[-s]) + 0.0f;
            }
        }
    }
    wp_ = (wp_ - n) & mask;
}

template <bool kShift>
void FxPlate::run(const float* in, float* outL, float* outR, int n, float inGain) {
    float* const r = ring_.data();
    const int mask = mask_;
    int wp = wp_;
    // the members the loop reads, in locals: every ring write could alias them
    const float kIn = kIn_, kIn2 = 0.833f * kIn_, kRt = kRt_, kLp = kLp_, kHp = kHp_, depth = depth_, centre = modCentre_, early = early_;
    float lp1 = lp1_, lp2 = lp2_, hp = hp_, lfoU = lfoU_, lfoV = lfoV_;
    int step = lfoStep_;
    const int pre = head_[kLines - 1] + pre_, preHead = head_[kLines - 1], arm9 = modBase_, shiftBase = shiftBase_;
    const float shimmer = shimmer_, og = out_;
    int ph = shiftPh_;
    auto at = [&](int off) -> float& { return r[(wp + off) & mask]; };
    const int* const qh = head_;
    const int* const qt = tail_;
    const int* const qtl = tapL_;
    const int* const qtr = tapR_;
    const int* const qel = earlyL_;
    const int* const qer = earlyR_;
    const int qPre = pre, qPreHead = preHead, q9 = arm9;
    auto A = at;
    for (int s = 0; s < n; ++s) {
        wp = (wp - 1) & mask;
        if (++step >= 32) {
            step = 0;
            const float u = lfoU;
            lfoU = lfoC_ * u - lfoS_ * lfoV;
            lfoV = lfoS_ * u + lfoC_ * lfoV;
        }
        float x = inGain * in[s];
        hp += kHp * (x - hp);
        x -= hp;
        A(qPreHead) = x;
        x = A(qPre);
        float eL = 0.0f, eR = 0.0f;
        if (early > 0.0f) {
            for (int k = 0; k < kEarly; ++k) {
                eL += kEarlyGain[k] * A(qel[k]);
                eR += kEarlyGain[k] * A(qer[k]);
            }
            eL *= early;
            eR *= early;
        }
        // the input allpasses, written out (gcc kept them a loop with a select per pass): lines 0-1 at kIn, 2-3 at kIn2
        static_assert(kInputAps == 4, "the input allpasses below are written out for four");   // count-ok: Dattorro's four
        { const float t = A(qt[0]); const float v = x + kIn * t; A(qh[0]) = v; x = t - kIn * v; }
        { const float t = A(qt[1]); const float v = x + kIn * t; A(qh[1]) = v; x = t - kIn * v; }
        { const float t = A(qt[2]); const float v = x + kIn2 * t; A(qh[2]) = v; x = t - kIn2 * v; }
        { const float t = A(qt[3]); const float v = x + kIn2 * t; A(qh[3]) = v; x = t - kIn2 * v; }
        // arm A: from arm B's end (modulated), damped, two allpasses, its delay
        const float rp = centre + depth * lfoU;
        const int ri = (int)rp;
        const float rf = rp - (float)ri;
        const float m0 = A(q9 + ri), m1 = A(q9 + ri + 1);
        float a = x + kRt * (m0 + rf * (m1 - m0));
        lp1 += kLp * (a - lp1);
        a = lp1;
        { const float t = A(qt[4]); const float v = a - kArmAp * t; A(qh[4]) = v; a = t + kArmAp * v; }
        { const float t = A(qt[5]); const float v = a + kArmAp * t; A(qh[5]) = v; a = t - kArmAp * v; }
        A(qh[6]) = a;
        // arm B: from arm A's end; CLOUD swaps part of it for the same signal an octave up
        float fb = A(qt[6]);
        if (kShift) {
            // two heads whose delay falls a sample per sample (twice the speed: an octave up), half a window apart, each faded in and out by
            // a triangle; the two triangles sum to one. Whole-sample steps, so no interpolation
            at(shiftBase) = fb;
            ph = (ph + 1) & (kShiftWindow - 1);
            const int phB = (ph + kShiftWindow / 2) & (kShiftWindow - 1);
            const float fa = (float)ph * (2.0f / kShiftWindow), gA = fa < 1.0f ? fa : 2.0f - fa;
            const float up = gA * at(shiftBase + kShiftWindow - ph) + (1.0f - gA) * at(shiftBase + kShiftWindow - phB);
            fb += shimmer * (up - fb);
        }
        float b = x + kRt * fb;
        lp2 += kLp * (b - lp2);
        b = lp2;
        { const float t = A(qt[7]); const float v = b + kArmAp * t; A(qh[7]) = v; b = t - kArmAp * v; }
        { const float t = A(qt[8]); const float v = b - kArmAp * t; A(qh[8]) = v; b = t + kArmAp * v; }
        A(qh[9]) = b;
        outL[s] = og * (A(qtl[0]) + A(qtl[1]) - A(qtl[2]) + A(qtl[3])) + eL;
        outR[s] = og * (A(qtr[0]) + A(qtr[1]) - A(qtr[2]) + A(qtr[3])) + eR;
    }
    wp_ = wp;
    lp1_ = lp1; lp2_ = lp2; hp_ = hp; lfoU_ = lfoU; lfoV_ = lfoV; lfoStep_ = step; shiftPh_ = ph;
}

bool FxPlate::clearSome(int samples) {
    const int total = (int)ring_.size();
    const int end = clearPos_ + samples > total ? total : clearPos_ + samples;
    for (int k = clearPos_; k < end; ++k) ring_[(size_t)k] = 0.0f;
    writePeak_ = end - clearPos_ > writePeak_ ? end - clearPos_ : writePeak_;
    clearPos_ = end;
    if (end < total) return false;
    clearPos_ = 0;
    wp_ = 0;
    flatLeft_ = 0;
    lp1_ = lp2_ = hp_ = 0.0f;
    lfoU_ = 1.0f;
    lfoV_ = 0.0f;
    lfoStep_ = 0;
    shiftPh_ = 0;
    if (gliding_) {   // nothing left to fade: the lines are where they were going
        for (int i = 0; i < kLines - 1; ++i) len_[i] = tgt_[i];
        gliding_ = false;
        moving_ = -1;
        kRt_ = kRtTo_;
        offsets();
    }
    return true;
}

void FxPlate::reset() {
    clearPos_ = 0;
    clearSome((int)ring_.size());
}

}  // namespace fx
