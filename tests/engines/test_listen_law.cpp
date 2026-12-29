// The marks a listened knob shows (engines/ListenLaw.h) are where it sounds: every listen point of every preset,
// rendered with the listen on, is much nearer to its knobs turned by hand to where the law puts them than to the sound
// nobody moved.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "EngineHost.h"
#include "Measure.h"
#include "engines/ListenLaw.h"
#include "engines/Registry.h"

using namespace engines;

// 0 (the same) up: the energy in third octaves in 25 ms frames, each sound at its own loudness, so that a phase or a
// level the engine evens out is no difference.
static std::vector<double> picture(const std::vector<float>& x) {
    constexpr int kFrame = 1024;
    std::vector<double> out;
    double all = 0;
    for (size_t at = 0; at + kFrame <= x.size(); at += kFrame) {
        const Spectrum s = spectrum(std::vector<float>(x.begin() + (long)at, x.begin() + (long)at + kFrame), kFrame);
        double lo = 40;
        for (; lo < 16000; lo *= 1.26) {
            double e = 0;
            for (size_t i = (size_t)(lo / s.hzPerBin); i <= (size_t)(lo * 1.26 / s.hzPerBin); ++i)
                e += s.mag[i] * s.mag[i];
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

static void engine(const EngineDesc& d) {
    if (d.flags & kReadsStrip) return;   // it plays what comes in: tests/audio/test_live.cpp
    constexpr int kLen = 9600;
    for (int p = 0; p < cap::kListenPoints; ++p) {
        const ListenPoint& pt = d.listen[p];
        if (!pt.name && p) continue;   // (an engine names as many as it has)
        CHECK(pt.name && pt.knob[0] < d.nParams && (pt.knob[1] == kNoParam || pt.knob[1] < d.nParams));
        double miss = 0, moved = 0, worst = 0;
        std::string at;
        for (int k = 0; k < d.presets.count; ++k)
            for (const float x : {-0.5f, -0.2f, 0.2f, 0.5f}) {
                const int16_t* const pre = d.presets.values(k);
                enginehost::Lane listened(d, pre);
                listened.mod.listen[p] = x;
                int16_t v[cap::kSoundParams] = {};
                for (int i = 0; i < d.nParams; ++i)
                    v[i] = (int16_t)std::lround(listenMoves(pt, d.params[i], (uint8_t)i, pre[i], x));
                enginehost::Lane turned(d, v);
                const std::vector<float> a = enginehost::play(listened, {{0, 127, 60}}, kLen),
                                         b = enginehost::play(turned, {{0, 127, 60}}, kLen);
                const double m = apart(a, b), n = apart(a, enginehost::hitOnce(d, pre, kLen));
                miss += m;
                moved += n;
                if (n > 1e-5 && m / n > worst) {
                    worst = m / n;
                    at = std::string(d.presets.name(k)) + " at " + std::to_string(x);
                }
            }
        printf("%-7s %-9s the turned knob misses the listen by %5.1f%% of what the listen moves; worst %5.1f%% (%s)\n",
               d.name, pt.name, 100 * miss / moved, 100 * worst, at.c_str());
        CHECK(moved > 0);
        // METAL SPREAD: a cluster that opens a moment after the hit beats differently from one struck open
        CHECK(miss < 0.35 * moved);
    }
}

int main() {
    for (int i = 0; i < count(); ++i) engine(*at(i));
    std::printf("listen law: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
