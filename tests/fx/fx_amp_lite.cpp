// The amp's LITE voicing (perf audit W17) against the full model it stands in for: every model across its drive, with and without a cabinet,
// lands within kTolDb of the full model's loudness (so the governor's step down is no level jump), stays bounded, and is silent on silence.
// FxAmp switches between the two through its fade, and back. And the full model's filter (TapSvf) is TptSvf, also while its corner moves.
#include <cmath>
#include <cstdio>

#include <nemesis/dsp/TapSvf.h>

#include "fx/AmpLite.h"
#include "fx/FxAmp.h"

static int fails = 0;
static void ok(bool c, const char* what, double v) {
    std::printf("%s %s: %.2f\n", c ? "ok" : "FAIL", what, v);
    if (!c) ++fails;
}

constexpr float kSr = 44100.0f;
constexpr int kBlock = 32;          // count-ok: the firmware's block
constexpr float kTolDb = 2.0f;

// plucked notes: a decaying saw an octave apart, a new note every 0.25 s, loud ones and quiet ones
static float pluck(long n) {
    const long note = n / 11025, t = n % 11025;   // count-ok: a quarter second at kSr
    const float hz = (note & 1) ? 110.0f : 220.0f;
    const float amp = (note % 3 == 0) ? 0.6f : 0.2f;   // count-ok: every third note loud
    const float ph = std::fmod(hz * (float)t / kSr, 1.0f);
    return amp * (2.0f * ph - 1.0f) * std::exp(-(float)t / 4000.0f);
}

static double rmsDb(const float* x, long n) {
    double s = 0.0;
    for (long i = 0; i < n; ++i) s += (double)x[i] * x[i];
    return 10.0 * std::log10(s / (double)n + 1e-30);
}

int main() {
    constexpr long kLen = (long)(3.0f * kSr) / kBlock * kBlock;   // whole blocks
    constexpr long kSkip = (long)(0.25f * kSr);   // the full model's fade in and glides
    static float full[kLen], lite[kLen];
    static const char* const kNames[5] = {"", "clean", "crunch", "lead", "bass"};
    for (int model = 1; model <= 4; ++model)   // count-ok: FxAmp's models
        for (int cab : {2, 0})                   // count-ok: FxAmp's 2x12, and none
            for (float drive : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
                static fx::FxAmp amp;
                fx::AmpSettings s;
                s.model = model;
                s.drive = drive;
                s.cab = cab;
                amp.prepare(kSr);
                amp.set(s);
                fx::AmpLite lt;
                lt.prepare(kSr);
                static const int kCab[4] = {(int)nemesis::dsp::GampEffect::Cabinet::Direct, (int)nemesis::dsp::GampEffect::Cabinet::Single12,
                                            (int)nemesis::dsp::GampEffect::Cabinet::Dual12, (int)nemesis::dsp::GampEffect::Cabinet::Quad12};
                lt.set(model, drive, 0.0f, 0.0f, 0.0f, kCab[cab], 0.0f);
                float peak = 0.0f;
                for (long n = 0; n < kLen; n += kBlock) {
                    float l[kBlock], r[kBlock];
                    for (int i = 0; i < kBlock; ++i) l[i] = r[i] = lite[n + i] = pluck(n + i);
                    amp.process(l, r, kBlock);
                    for (int i = 0; i < kBlock; ++i) full[n + i] = l[i];
                    lt.process(lite + n, kBlock);
                }
                for (long n = 0; n < kLen; ++n) peak = std::fmax(peak, std::fabs(lite[n]));
                const double d = rmsDb(lite + kSkip, kLen - kSkip) - rmsDb(full + kSkip, kLen - kSkip);
                char what[96];
                std::snprintf(what, sizeof what, "%s cab %d drive %.1f: LITE - full (dB)", kNames[model], cab, drive);
                ok(std::fabs(d) <= kTolDb, what, d);
                std::snprintf(what, sizeof what, "%s cab %d drive %.1f: peak", kNames[model], cab, drive);
                ok(std::isfinite(peak) && peak < 4.0f, what, peak);
            }
    {   // silence in, silence out
        fx::AmpLite lt;
        lt.prepare(kSr);
        lt.set(3, 1.0f, 6.0f, -6.0f, 6.0f, 0, 6.0f);   // count-ok: lead, every knob off noon
        float x[kBlock] = {};
        float pk = 0.0f;
        for (int k = 0; k < 100; ++k) {   // count-ok: a few blocks
            for (float& v : x) v = 0.0f;
            lt.process(x, kBlock);
            for (float v : x) pk = std::fmax(pk, std::fabs(v));
        }
        ok(pk == 0.0f, "silence in, silence out", pk);
    }
    {   // FxAmp steps to LITE and back through its fade: no jump bigger than the signal's own
        static fx::FxAmp amp;
        amp.prepare(kSr);
        fx::AmpSettings s;
        s.model = 2;   // count-ok: crunch
        s.drive = 0.5f;
        amp.set(s);
        float last = 0.0f, worst = 0.0f;
        for (long n = 0; n < (long)(2.0f * kSr); n += kBlock) {
            if (n == (long)(0.5f * kSr)) { s.lite = true; amp.set(s); }
            if (n == (long)(1.2f * kSr)) { s.lite = false; amp.set(s); }
            float l[kBlock], r[kBlock];
            for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.3f * std::sin(6.2831853f * 220.0f * (float)(n + i) / kSr);   // count-ok: a held note
            amp.process(l, r, kBlock);
            for (int i = 0; i < kBlock; ++i) { worst = std::fmax(worst, std::fabs(l[i] - last)); last = l[i]; }
        }
        ok(worst < 0.5f, "FxAmp full -> LITE -> full: largest step between samples", worst);
    }
    {   // TapSvf against TptSvf: any mix of the taps, corners from the core's flux to the cabinet's top, another corner every 50 samples
        using nemesis::dsp::Real;
        for (float hz : {15.0f, 250.0f, 5000.0f, 15000.0f}) {
            nemesis::dsp::TptSvf was;
            nemesis::dsp::TapSvf is;
            was.prepare(kSr);
            double off = 0.0, all = 0.0;
            for (long n = 0; n < kLen; ++n) {
                if (n % 50 == 0) {   // count-ok: often, and inside a note
                    const float at = hz * (1.0f + 0.3f * std::sin((float)n * 0.001f)), q = 0.7f + 0.5f * std::cos((float)n * 0.0013f);
                    was.setCutoff(at, q);
                    is.setCutoff(kSr, at, q);
                    is.mix(0.3f, 1.7f, -0.6f);   // count-ok: any mix
                }
                const float x = pluck(n);
                const nemesis::dsp::TptSvf::Outputs o = was.processSample(x);
                nemesis::dsp::TapSvf::Held h = is.hold();
                const Real y = h.step(x);
                is.keep(h);
                const double want = 0.3 * x + 1.7 * o.bp - 0.6 * o.lp, d = (double)y - want;
                off += d * d;
                all += want * want;
            }
            char what[96];
            std::snprintf(what, sizeof what, "TapSvf at %.0f Hz: difference from TptSvf (dB)", hz);
            const double db = 10.0 * std::log10(off / all + 1e-30);
            ok(db < -100.0, what, db);
        }
    }
    std::printf("%s\n", fails ? "FAILED" : "all ok");
    return fails ? 1 : 0;
}
