// The master limiter (fx/FxLimit.h): untouched under the knee, bit for bit; nothing ever past full scale; a loud steady tone turned down, not
// bent; bass does not work the gain; it lets go; left and right move together; the gain never steps.
#include <math.h>
#include <stdio.h>

#include <limits>
#include <vector>

#include "fx/FxLimit.h"

static int fails = 0;
static void ok(bool c, const char* what, double v) {
    printf("%s %s: %.5f\n", c ? "ok" : "FAIL", what, v);
    if (!c) ++fails;
}

constexpr float kSr = 44100.0f;
constexpr int kBlock = 32;   // count-ok: the board's block

struct Out { std::vector<float> l, r; float pl = 0, pr = 0; float env = 0; };

template <class F> static Out run(double sec, F in, float gain = 1.0f) {   // in(t, l, r)
    fx::FxLimit m;
    m.prepare(kSr);
    Out o;
    for (long t = 0; t < (long)(sec * kSr); t += kBlock) {
        float l[kBlock], r[kBlock];
        for (int i = 0; i < kBlock; ++i) in(t + i, l[i], r[i]);
        m.process(l, r, kBlock, gain, o.pl, o.pr);
        for (int i = 0; i < kBlock; ++i) { o.l.push_back(l[i]); o.r.push_back(r[i]); }
    }
    o.env = m.envelope();
    return o;
}
static float tone(float hz, long t) { return (float)sin(6.283185307179586 * hz * (double)t / kSr); }

// what is left of a steady tone once its fundamental is taken out, in dB under it (the last whole second)
static double distortion(const std::vector<float>& x, float hz) {
    const size_t n = (size_t)kSr, a = x.size() - n;
    double s = 0, c = 0, e = 0;
    for (size_t i = 0; i < n; ++i) { const double w = 6.283185307179586 * hz * (double)i / kSr; s += x[a + i] * sin(w); c += x[a + i] * cos(w); e += (double)x[a + i] * x[a + i]; }
    const double f = 2.0 * (s * s + c * c) / (double)n;
    return 10.0 * log10(fmax(e - f, 1e-12) / f);
}
// the same tone through the bare curve the mix had before
static double bent(float hz, float amp) {
    std::vector<float> x;
    for (long t = 0; t < (long)(2 * kSr); ++t) { const float v = amp * tone(hz, t), a = fabsf(v); x.push_back(a > fx::FxLimit::kKnee ? v * fx::FxLimit::gainAt(a) : v); }
    return distortion(x, hz);
}

int main() {
    {
        const Out o = run(1.0, [](long t, float& l, float& r) { l = 1.1f * tone(220, t); r = 0.9f * tone(331, t); }, 0.7f);
        bool same = true;
        for (long t = 0; t < (long)o.l.size(); ++t) same = same && o.l[(size_t)t] == 1.1f * tone(220, t) * 0.7f && o.r[(size_t)t] == 0.9f * tone(331, t) * 0.7f;
        ok(same && o.env == 0.0f, "under the knee: MAIN's gain and nothing else, bit for bit", o.pl);
        ok(fabs(o.pl - 0.77) < 1e-3 && fabs(o.pr - 0.63) < 1e-3, "the meters' peaks are the output's", o.pr);
    }
    for (const float amp : {1.0f, 1.4f, 2.8f, 8.0f}) {   // count-ok: 0, +3, +9, +18 dBFS
        double most = 0, clean = -200, was = 0;
        for (const float hz : {41.0f, 110.0f, 1000.0f}) {
            const Out o = run(3.0, [&](long t, float& l, float& r) { l = r = amp * tone(hz, t); });
            most = fmax(most, fmaxf(o.pl, o.pr));
            clean = fmax(clean, distortion(o.l, hz));
            was = fmin(was, bent(hz, amp));
        }
        printf("  peak %.1f: worst distortion %.1f dB, the bare curve's best %.1f dB\n", amp, clean, was);
        ok(most <= 1.0, "never past full scale", most);
        ok(clean < -50.0 && clean < was - 15.0, "a steady tone is turned down, not bent (dB, 41 Hz to 1 kHz)", clean);
    }
    {   // a loud hit over a quiet tone: the tone dips, comes back whole, and the gain it moves by has no step
        const auto in = [](long t, float& l, float& r) {
            const float hit = t >= 8820 && t < 11025 ? 2.0f * tone(60, t - 8820) * (1.0f - (float)(t - 8820) / 2205.0f) : 0.0f;
            l = hit + 0.2f * tone(500, t);
            r = 0.2f * tone(500, t);   // the hit is on the left only
        };
        const Out o = run(1.5, in);
        double low = 1.0, step = 0.0, prev = 1.0;
        long back = 0;
        for (long t = 0; t < (long)o.r.size(); ++t) {
            float l, r;
            in(t, l, r);
            if (fabsf(r) < 0.05f) continue;
            const double g = o.r[(size_t)t] / r;
            low = fmin(low, g);
            if (g > prev) step = fmax(step, g - prev);
            prev = g;
            if (g < 1.0) back = t;
        }
        ok(low < 0.6, "one gain for both sides: a hit on the left turns the right down with it", low);
        ok(step < 0.003, "it lets go smoothly (the largest rise of the gain between two samples heard)", step);
        ok(back / (double)kSr < 0.8 && o.env == 0.0f, "and entirely: the mix is untouched again by (s; the hit ends at 0.25)", back / (double)kSr);
    }
    {   // bad samples do not hold it down
        const Out o = run(2.0, [](long t, float& l, float& r) { l = r = t == 100 ? std::numeric_limits<float>::infinity() : t == 200 ? std::nanf("") : 0.3f * tone(440, t); });
        const float want = 0.3f * tone(440, (long)o.l.size() - 1);
        ok(o.env == 0.0f && o.l.back() == want, "an infinity or a NaN passes and is forgotten", o.l.back());
    }
    printf("%s fx_limit\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
