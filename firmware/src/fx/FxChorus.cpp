#include "fx/FxChorus.h"
#include "core/Cold.h"
#include "fx/ReadLine.h"

#include <string.h>

namespace fx {

DBOY_COLD void FxChorus::prepare(float sr) {
    sr_ = sr;
    for (int i = 0; i <= kTable; ++i) sinTab_[i] = sinf(6.2831853f * (float)i / (float)kTable);
    ret_.setTime(8.0f, sr);
    ret_.snap(0.0f);
    delayS_.setTime(25.0f, sr);     // the delay and the sweep depth move the read pointer: they glide
    depthS_.setTime(25.0f, sr);
    toneS_.setTime(30.0f, sr);
    toneS_.snap(lpCoef(8000.0f, sr));
    delayS_.snap(12.0f);
    depthS_.snap(0.0f);
    reset();
}

void FxChorus::reset() {
    memset(ring_, 0, sizeof(ring_));
    for (int c = 0; c < 2; ++c) hpState_[c] = lp_[c] = 0.0f;
    w_ = 0;
    ret_.jump(0.0f);   // (its target stands: the return comes back in from silence)
}

void FxChorus::set(float rateHz, float depth, float delayMs, float feedback, float width, float toneHz, float hpfHz, float returnLin) {
    inc_ = rateHz / sr_;
    const float topMs = kTopSamples * 1000.0f / sr_;   // (30.7 ms at 44.1 kHz: over the knob's top, so nothing is held there)
    if (delayMs > topMs) delayMs = topMs;
    delayS_.set(delayMs);
    depthS_.set(depth * delayMs * 0.5f);     // the sweep: up to half the base delay either way
    fb_ = feedback;
    width_ = width;
    toneS_.set(lpCoef(toneHz, sr_));
    hpA_ = lpCoef(hpfHz, sr_);
    ret_.set(returnLin);
}

float FxChorus::lfo(float ph) const {
    const float x = (ph - floorf(ph)) * (float)kTable;
    const int i = (int)x;
    const float f = x - (float)i;
    return sinTab_[i] + (sinTab_[i + 1] - sinTab_[i]) * f;
}

void FxChorus::wake() {
    ret_.snap(ret_.tgt);
    delayS_.snap(delayS_.tgt);
    depthS_.snap(depthS_.tgt);
    toneS_.snap(toneS_.tgt);
}

float FxChorus::process(const float* inL, const float* inR, float* outL, float* outR, int n) {
    const float* in[2] = {inL, inR};
    float* out[2] = {outL, outR};
    float peak = 0.0f;
    float* const ring[2] = {ring_[0], ring_[1]};   // count-ok: left, right
    const float fb = fb_, hpA = hpA_, msToS = sr_ * 0.001f, lag = 0.5f * width_, inc = inc_;
    float hp[2] = {hpState_[0], hpState_[1]}, lp[2] = {lp_[0], lp_[1]};   // count-ok: left, right
    int w = w_;
    for (int i0 = 0; i0 < n; i0 += kCtl) {
        // a control block: the glides and the LFO at its two ends, the read point and the return a straight line between them
        const int m = n - i0 < kCtl ? n - i0 : kCtl;
        const float del0 = delayS_.cur, dep0 = depthS_.cur, ph0 = phase_;
        const float del1 = delayS_.advance(m), dep1 = depthS_.advance(m), toneA = toneS_.advance(m);
        ret_.advance(m);
        const float g0 = ret_.from, gStep = ret_.step;   // (locals: the ring stores could alias the members)
        phase_ += inc * (float)m;
        if (phase_ >= 1.0f) phase_ -= 1.0f;
        const float invM = 1.0f / (float)m;
        for (int c = 0; c < 2; ++c) {
            // the high-pass on the input keeps the lows out of the chorus; the right LFO trails by width * half a cycle
            const float off = c ? lag : 0.0f;
            const float d0 = (del0 + dep0 * lfo(ph0 + off)) * msToS, d1 = (del1 + dep1 * lfo(phase_ + off)) * msToS;
            const float dStep = (d1 - d0) * invM;
            const float* x = in[c] + i0;
            float* y = out[c] + i0;
            float* r = ring[c];
            float h = hp[c], l = lp[c];
            int wc = w;
            // the read steps through the line one sample at a time, but for the odd one passed twice or passed over: runs between those, and up to
            // the ring's end, with a mix that slides (`at`: how far past sample `k` the read is)
            const float d = d0 + dStep;
            int k = (int)d + 1;
            float at = (float)k - d, g = g0 + gStep;
            k = wc - k;
            for (int j = 0; j < m;) {
                while (at < 0.0f) { at += 1.0f; --k; }   // (while: DELAY turned from stop to stop moves the read by more than a sample a sample)
                while (at >= 1.0f) { at -= 1.0f; ++k; }
                k &= kRing - 1;
                int run = readRun(at, dStep, m - j);
                run = run < kRing - wc ? run : kRing - wc;
                run = k == kRing - 1 ? 1 : run < kRing - 1 - k ? run : kRing - 1 - k;   // (from the ring's last sample to its first: one)
                float a = r[k];
                const float* p = k == kRing - 1 ? r : r + k + 1;
                float* q = r + wc;
                for (const float* const end = x + run; x < end;) {
                    const float in0 = *x++, b = *p++;
                    h += hpA * (in0 - h);
                    l += toneA * (a + (b - a) * at - l);
                    a = b;
                    *q++ = (in0 - h) + fb * l;
                    *y++ = l * g;
                    peak = fmaxf(peak, fabsf(l));   // (the tail detector looks before the return)
                    at -= dStep;
                    g += gStep;
                }
                j += run;
                k += run;
                wc = (wc + run) & (kRing - 1);
            }
            hp[c] = h;
            lp[c] = l;
        }
        w = (w + m) & (kRing - 1);
    }
    hpState_[0] = hp[0], hpState_[1] = hp[1], lp_[0] = lp[0], lp_[1] = lp[1];
    w_ = w;
    return peak;
}

}  // namespace fx
