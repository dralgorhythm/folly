// Feel test 10's dynamic half (D04 #179, research/demo-plan.md section 2): in the demo set, STAB's brightness tracks Sandpile's TENSION. The
// set's Ground 1b plays for 16 bars on the lean voice (DBOY_LEAN: listens run only there), STAB alone, twice: with its CUTOFF listen and with
// the listen's DEPTH at 0. Per bar, the spectral centroid with the listen over the centroid without it (the chord's own pitch divides out)
// must follow the bar's mean TENSION, correlation >= 0.7, and open the stab by 10% or more in the bars where the pile is most loaded.
// Prints "feel 10 pass|fail" (tools/slice_report.py ANDs it with demo_feel's static half).
//   ctest --test-dir tests/build -R demo_listen
#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <complex>
#include <vector>

#include <nemesis/dsp/CathodeOscCore.h>
#include <nemesis/dsp/ForkConfig.h>

#include "PresetHost.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "audio/Instrument.h"

using namespace app;

namespace {
constexpr double kRate = 48000.0;
constexpr int kBlock = 32, kBars = 16, kStab = 7, kSandpile = 1, kTension = 0;   // DemoSet.cpp: lane 8, world slot B, reading 0

struct Take { std::vector<float> mono; std::vector<double> tension; int bpm = 0; };

Take render(bool listen) {
    static Project pj;
    makeDemo(pj);
    pj.grounds[0] = pj.grounds[1];   // Ground 1b, where the set's STAB comes in (bars 33-48), from PLAY
    for (int l = 0; l < kLanes; ++l) pj.sounds[l].mute = l != kStab;
    if (!listen) for (Listen& c : pj.sounds[kStab].listens) c.depth = 0;
    Transport tp;
    static SampleLib lib;
    static std::vector<int16_t> store(kFactoryFrames);
    buildFactorySamples(lib, store.data(), store.size());
    static audio::Instrument inst;
    inst.init(kRate, pj, tp, lib);
    tp.playing = 1;
    tp.playGen = 1;
    Take t;
    t.bpm = pj.grounds[0].bpm;
    const int blocks = (int)(kBars * 4 * 60.0 / t.bpm * kRate / kBlock);
    float l[kBlock], r[kBlock];
    for (int b = 0; b < blocks; ++b) {
        inst.beginBlock();
        inst.render(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i) t.mono.push_back(0.5f * (l[i] + r[i]));
        t.tension.push_back(inst.sequencer()->reading(kSandpile, kTension));
    }
    return t;
}

double centroid(const float* x, size_t n) {   // a plain DFT would be slow at a bar's length: a radix-2 FFT over the bar, zero-padded
    size_t m = 1;
    while (m < n) m <<= 1;
    std::vector<std::complex<double>> a(m);
    for (size_t i = 0; i < n; ++i) a[i] = x[i] * (0.5 - 0.5 * cos(2 * M_PI * i / (n - 1)));
    for (size_t i = 1, j = 0; i < m; ++i) {
        size_t bit = m >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= m; len <<= 1) {
        const std::complex<double> w(cos(-2 * M_PI / len), sin(-2 * M_PI / len));
        for (size_t i = 0; i < m; i += len) {
            std::complex<double> u(1);
            for (size_t k = 0; k < len / 2; ++k, u *= w) {
                const std::complex<double> p = a[i + k], q = a[i + k + len / 2] * u;
                a[i + k] = p + q;
                a[i + k + len / 2] = p - q;
            }
        }
    }
    double e = 0, fe = 0;
    for (size_t k = 1; k < m / 2; ++k) {
        const double p = std::norm(a[k]);
        e += p;
        fe += p * k * kRate / m;
    }
    return e > 1e-18 ? fe / e : 0;
}
}  // namespace

int main() {
    shippedPresets();
    nemesis::dsp::CathodeOscCore::setLazyMacro(true);   // the firmware's DSP settings (main.cpp), as render_song sets them
    nemesis::dsp::fork::Config::idleMatrixSkip = true;
    nemesis::dsp::fork::Config::skipSilentSlots = true;
    nemesis::dsp::fork::Config::stereoTwin = true;
    nemesis::dsp::fork::Config::lanes = false;
    const Take on = render(true), off = render(false);
    const double bar = 4 * 60.0 / on.bpm * kRate;
    std::vector<double> ratio, tension;
    for (int b = 0; b < kBars; ++b) {
        const size_t i0 = (size_t)(b * bar), i1 = std::min((size_t)((b + 1) * bar), on.mono.size());
        if (i1 <= i0) break;
        const double c0 = centroid(&off.mono[i0], i1 - i0);
        if (c0 <= 0) continue;   // (a silent bar says nothing)
        ratio.push_back(centroid(&on.mono[i0], i1 - i0) / c0);
        double t = 0;
        const size_t b0 = i0 / kBlock, b1 = std::max(b0 + 1, i1 / kBlock);
        for (size_t k = b0; k < b1 && k < on.tension.size(); ++k) t += on.tension[k];
        tension.push_back(t / (double)(b1 - b0));
    }
    const size_t n = ratio.size();
    double mr = 0, mt = 0;
    for (size_t i = 0; i < n; ++i) { mr += ratio[i]; mt += tension[i]; }
    mr /= n ? n : 1;
    mt /= n ? n : 1;
    double sxy = 0, sxx = 0, syy = 0;
    for (size_t i = 0; i < n; ++i) { sxy += (ratio[i] - mr) * (tension[i] - mt); sxx += (ratio[i] - mr) * (ratio[i] - mr); syy += (tension[i] - mt) * (tension[i] - mt); }
    const double corr = sxx > 0 && syy > 0 ? sxy / sqrt(sxx * syy) : 0;
    std::vector<size_t> order(n);
    for (size_t i = 0; i < n; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return tension[a] > tension[b]; });
    double top = 0;
    const size_t q = std::max<size_t>(1, n / 4);
    for (size_t i = 0; i < q && i < n; ++i) top += ratio[order[i]];
    top /= q;
    printf("STAB brightness with the listen over without, per bar:");
    for (double r : ratio) printf(" %.2f", r);
    printf("\ncorrelation with TENSION %.2f (>= 0.70), the most loaded quarter %.2fx (>= 1.10), %zu bars\n", corr, top, n);
    const bool pass = n >= (size_t)kBars / 2 && corr >= 0.7 && top >= 1.10;
    printf("feel 10 %s\n", pass ? "pass" : "fail");
    return pass ? 0 : 1;
}
