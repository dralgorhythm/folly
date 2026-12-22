// What a good reverb tail does, held for every model (audit W76): it repeats no pattern (a metallic ring), it falls evenly, its two sides stay
// apart, and DECAY changes its length over the whole knob. An impulse through each model at the knobs' defaults. Fading noise, the ideal,
// reads 0.02 repeat, 0.3 dB of sag and 0.0 alike. Each limit is what the model reads today and a little room: lower one that
// gets better, and raise none without a listen.
#include <math.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

#include "fx/FxReverb.h"

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 64;
using Side = std::vector<float>;

struct Limits { float repeat, sag, alike, decays; };   // `decays`: the tail at DECAY 0.8 s over the one at 0.2 s
constexpr Limits kLimits[] = {
    {0.38f, 1.3f, 0.10f, 2.0f},   // HALL
    {0.28f, 1.15f, 0.10f, 1.3f},   // PLATE
    {0.28f, 1.1f, 0.10f, 2.0f},   // ROOM (0.23 at its longest)
    {0.64f, 1.0f, 0.10f, 3.0f},   // SPRING: two springs, and a spring repeats
    {0.30f, 1.2f, 0.10f, 1.2f},   // CLOUD
};
static_assert(sizeof(kLimits) / sizeof(kLimits[0]) == (size_t)fx::kReverbModelCount, "a row for every reverb model");

void impulse(int model, float decay, float sec, Side& l, Side& r) {
    const int n = (int)(sec * kSr) / kBlock * kBlock;
    l.assign((size_t)n, 0.0f);
    r.assign((size_t)n, 0.0f);
    auto fx = std::make_unique<fx::FxReverb>();
    fx->prepare(kSr);
    fx->setModel(model);
    fx->set(0.6f, decay, 6000.0f, 0.0f, 1.0f, 0.3f, 120.0f, 1.0f);   // app/FxParams.cpp's defaults, no PRE-DLY
    fx->wake();
    float in[kBlock] = {2.0f};
    for (int i = 0; i < n; i += kBlock) {
        fx->process(in, &l[(size_t)i], &r[(size_t)i], kBlock);
        in[0] = 0.0f;
    }
}
// Seconds to -60 dB, from the energy still to come between -5 and -35 dB
float fall(const Side& x) {
    std::vector<double> left(x.size() + 1, 0.0);
    for (size_t i = x.size(); i-- > 0;) left[i] = left[i + 1] + (double)x[i] * x[i];
    size_t a = 0, b = 0;
    while (a < x.size() && left[a] > left[0] * 0.3162) ++a;
    for (b = a; b < x.size() && left[b] > left[0] * 0.0003162;) ++b;
    return 2.0f * (float)(b - a) / kSr;
}
struct Tail { float repeat = 0.0f, ms = 0.0f, sag = 0.0f; };
// The tail between 0.4 and 1.65 s, 300 Hz up, its fall taken out: how much one pattern comes back (the largest autocorrelation 3 to 200 ms
// apart). And how far 50 ms steps stray from a straight fall over the first 3 s.
constexpr int kStep = (int)(0.05f * kSr);
struct Line { double base, slope, off; };
Line fit(const float* x, int steps) {   // the straight line through the steps' levels in dB, and the RMS distance from it
    std::vector<double> db((size_t)steps);
    double st = 0, sd = 0, stt = 0, sxd = 0, off = 0;
    for (int s = 0; s < steps; ++s) {
        double e = 1e-30;
        for (int i = 0; i < kStep; ++i) e += (double)x[s * kStep + i] * x[s * kStep + i];
        db[(size_t)s] = 10.0 * log10(e);
        st += s; sd += db[(size_t)s]; stt += (double)s * s; sxd += s * db[(size_t)s];
    }
    const double slope = (steps * sxd - st * sd) / (steps * stt - st * st), base = (sd - slope * st) / steps;
    for (int s = 0; s < steps; ++s) off += (db[(size_t)s] - base - slope * s) * (db[(size_t)s] - base - slope * s);
    return {base, slope, sqrt(off / steps)};
}
Tail look(const Side& x, Side& flat) {
    constexpr int kSteps = 25, kFrom = (int)(0.4f * kSr);
    flat.assign((size_t)(kStep * kSteps), 0.0f);
    float lo = 0.0f;
    const float k = 1.0f - expf(-6.2831853f * 300.0f / kSr);
    for (int i = kFrom - kStep; i < kFrom + (int)flat.size(); ++i) {
        lo += k * (x[(size_t)i] - lo);
        if (i >= kFrom) flat[(size_t)(i - kFrom)] = x[(size_t)i] - lo;
    }
    const Line at = fit(flat.data(), kSteps);
    double e0 = 0;
    for (size_t i = 0; i < flat.size(); ++i) {
        flat[i] *= (float)pow(10.0, -(at.base + at.slope * ((double)i / kStep - 0.5)) / 20.0);
        e0 += (double)flat[i] * flat[i];
    }
    Tail t;
    t.sag = (float)fit(&x[(size_t)(0.1f * kSr)], 60).off;
    for (int lag = (int)(0.003f * kSr); lag < (int)(0.2f * kSr); ++lag) {
        float c = 0.0f;
        for (size_t i = (size_t)lag; i < flat.size(); ++i) c += flat[i] * flat[i - (size_t)lag];
        const float share = fabsf(c) / (float)e0;
        if (share > t.repeat) { t.repeat = share; t.ms = 1000.0f * (float)lag / kSr; }
    }
    return t;
}
}  // namespace

int main() {
    bool good = true;
    for (int m = 0; m < fx::kReverbModelCount; ++m) {
        Side l, r, fl, fr;
        impulse(m, 2.5f, 3.2f, l, r);
        const Tail a = look(l, fl), b = look(r, fr), &worst = a.repeat > b.repeat ? a : b;
        double lr = 0, ll = 0, rr = 0;
        for (size_t i = 0; i < fl.size(); ++i) { lr += (double)fl[i] * fr[i]; ll += (double)fl[i] * fl[i]; rr += (double)fr[i] * fr[i]; }
        const float alike = (float)fabs(lr / sqrt(ll * rr)), sag = std::max(a.sag, b.sag);
        Side s, t;
        impulse(m, 0.2f, 3.0f, s, t);
        const float low = fall(s);
        impulse(m, 0.8f, 3.0f, s, t);
        const float decays = fall(s) / low;
        impulse(m, 11.0f, 3.2f, s, t);   // the longest DECAY: no pattern then either
        const float longest = std::max(look(s, fl).repeat, look(t, fr).repeat);
        const Limits& k = kLimits[m];
        const bool ok = worst.repeat <= k.repeat && longest <= k.repeat && sag <= k.sag && alike <= k.alike && decays >= k.decays;
        printf("%s %-7s repeats %.2f (every %.0f ms; at DECAY 11 s %.2f; at most %.2f), sag %.2f dB (%.2f), sides alike %.2f (%.2f), DECAY 0.2 to 0.8 s: %.1fx as long (at least %.1f)\n",
               ok ? "  " : "FAIL", fx::kReverbModels[m].name, worst.repeat, worst.ms, longest, k.repeat, sag, k.sag, alike, k.alike, decays, k.decays);
        good &= ok;
    }
    printf("%s fx_tails\n", good ? "ok" : "FAIL");
    return good ? 0 : 1;
}
