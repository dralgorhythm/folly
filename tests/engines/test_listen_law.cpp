// The marks a listened knob shows (engines/ListenLaw.h) are where it sounds: every listen point of every engine, rendered with the listen on and
// with its knobs turned by hand to where the law puts them, on every preset of the engine. The two must be much nearer to each other than to the
// sound nobody moved.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "EngineHost.h"
#include "Measure.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/ListenLaw.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/String.h"

using namespace engines;

// How far apart two sounds are, 0 (the same) up: the energy in third octaves in 25 ms frames, each sound at its own loudness, so that a phase that
// started elsewhere or a level the engine evens out when it compiles is no difference.
static std::vector<double> picture(const std::vector<float>& x) {
    constexpr int kFrame = 1024;
    std::vector<double> out;
    double all = 0;
    for (size_t at = 0; at + kFrame <= x.size(); at += kFrame) {
        const Spectrum s = spectrum(std::vector<float>(x.begin() + (long)at, x.begin() + (long)at + kFrame), kFrame);
        double lo = 40;
        for (; lo < 16000; lo *= 1.26) {
            double e = 0;
            for (size_t i = (size_t)(lo / s.hzPerBin); i <= (size_t)(lo * 1.26 / s.hzPerBin); ++i) e += s.mag[i] * s.mag[i];
            out.push_back(std::sqrt(e));
            all += e;
        }
    }
    for (double& v : out) v /= std::sqrt(all) + 1e-12;
    return out;
}
static double apart(const std::vector<float>& a, const std::vector<float>& b) {
    const std::vector<double> p = picture(a), q = picture(b);
    double s = 0;
    for (size_t i = 0; i < p.size(); ++i) s += (p[i] - q[i]) * (p[i] - q[i]);
    return std::sqrt(s);
}

template <class P>
static void engine(const EngineDesc& d, const P* presets, int count) {
    constexpr int kLen = 9600;
    for (int p = 0; p < cap::kListenPoints; ++p) {
        const ListenPoint& pt = d.listen[p];
        CHECK(pt.name && pt.knob[0] < d.nParams && (pt.knob[1] == kNoParam || pt.knob[1] < d.nParams));
        double miss = 0, moved = 0, worst = 0;
        std::string at;
        for (const P* q = presets; q < presets + count; ++q)
            for (const float x : {-0.5f, -0.2f, 0.2f, 0.5f}) {
                const P& pre = *q;
                enginehost::Lane listened(d, pre.v);
                listened.mod.listen[p] = x;
                int16_t v[cap::kSoundParams] = {};
                for (int i = 0; i < d.nParams; ++i) v[i] = (int16_t)std::lround(listenMoves(pt, d.params[i], (uint8_t)i, pre.v[i], x));
                enginehost::Lane turned(d, v);
                const std::vector<float> a = enginehost::play(listened, {{0, 127, 60}}, kLen), b = enginehost::play(turned, {{0, 127, 60}}, kLen);
                const double m = apart(a, b), n = apart(a, enginehost::hitOnce(d, pre.v, kLen));
                miss += m;
                moved += n;
                if (n > 1e-5 && m / n > worst) { worst = m / n; at = std::string(pre.name) + " at " + std::to_string(x); }
            }
        printf("%-7s %-9s the turned knob misses the listen by %5.1f%% of what the listen moves; worst %5.1f%% (%s)\n", d.name, pt.name, 100 * miss / moved, 100 * worst, at.c_str());
        CHECK(moved > 0);
        CHECK(miss < 0.35 * moved);   // (METAL SPREAD: a cluster that opens a moment after the hit beats differently from one struck open)
    }
}

int main() {
    engine(drum::kDesc, drum::kPresets, drum::kPresetCount);
    engine(metal::kDesc, metal::kPresets, metal::kPresetCount);
    engine(fm::kDesc, fm::kPresets, fm::kPresetCount);
    engine(modal::kDesc, modal::kPresets, modal::kPresetCount);
    engine(string::kDesc, string::kPresets, string::kPresetCount);
    engine(prism::kDesc, prism::kPresets, prism::kPresetCount);
    engine(grain::kDesc, grain::kPresets, grain::kPresetCount);
    std::printf("listen law: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
