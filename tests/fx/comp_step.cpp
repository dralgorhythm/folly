// FIREFORK B15 (CompEffect::setControlStep): the stepped gain computer against the per-sample original, one scene per path.
// Bus below AUTO takes the closed form (Exponential, a^K), which FxComp runs. Bus at AUTO (DualTc) and VCA (ConstantRate) take the
// K-calls branch, which no caller runs today. FET and Opto are feedback, so they fall back to the original loop and must match it exactly.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include <nemesis/dsp/CompEffect.h>

using nemesis::dsp::CompEffect;

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32, kStep = 8, kSeconds = 2;   // count-ok: FxComp's block and step; long enough for several releases

struct Scene {
    const char* name;
    CompEffect::Type type;
    float releaseMs;
    double minSnrDb;   // the stepped output against K = 1 (the difference as noise); < 0: must be bit-identical
};

std::vector<float> render(const Scene& s, int step, std::vector<float>& right) {
    CompEffect c;
    c.prepare(kSr, kBlock);
    c.setType((int)s.type);
    c.setSaturationEnabled(false);
    c.setMixPercent(100.0f);
    c.setMakeupDb(0.0f);
    c.setThresholdDb(-24.0f);
    c.setRatio(4.0f);
    c.setAttackMs(3.0f);
    c.setReleaseMs(s.releaseMs);
    c.setControlStep(step);
    const int n = (int)kSr * kSeconds / kBlock * kBlock;   // whole blocks
    std::vector<float> l((size_t)n), r((size_t)n);
    uint32_t rng = 7;
    float env = 0.0f;
    for (int i = 0; i < n; ++i) {
        if (i % 5513 == 0) env = 0.8f;   // a hit every 1/8 at 120 BPM
        env *= 0.9997f;
        rng = rng * 1664525u + 1013904223u;
        const float x = env * (float)(int32_t)rng * 4.6e-10f;
        l[(size_t)i] = x;
        r[(size_t)i] = 0.7f * x;
    }
    for (int i = 0; i < n; i += kBlock) c.process(&l[(size_t)i], &r[(size_t)i], kBlock);
    right = r;
    return l;
}
}  // namespace

int main() {
    // a hard scene: 3 ms attack, 4:1, -24 dB threshold under 1/8 noise hits. The gain reacts up to K-1 samples late to an onset and then
    // ramps, so this is where stepping shows most (about 50 dB; FxComp's own fx-comp golden moved at 74 dB). A broken step reads near 0 dB.
    constexpr double kTol = 45.0;
    const Scene scenes[] = {
        {"BUS Exponential (closed form, FxComp)", CompEffect::Type::Bus, 300.0f, kTol},
        {"BUS AUTO DualTc (K calls)", CompEffect::Type::Bus, 1200.0f, kTol},
        {"VCA ConstantRate (K calls)", CompEffect::Type::Vca, 300.0f, kTol},
        {"FET feedback (original loop)", CompEffect::Type::Fet, 300.0f, -1.0},
        {"OPTO feedback (original loop)", CompEffect::Type::Opto, 300.0f, -1.0},
    };
    int fails = 0;
    for (const Scene& s : scenes) {
        std::vector<float> r1, r8;
        const std::vector<float> l1 = render(s, 1, r1), l8 = render(s, kStep, r8);
        double sig = 0.0, err = 0.0;
        bool same = true;
        for (size_t i = 0; i < l1.size(); ++i) {
            sig += (double)l1[i] * l1[i] + (double)r1[i] * r1[i];
            const double dl = (double)l8[i] - l1[i], dr = (double)r8[i] - r1[i];
            err += dl * dl + dr * dr;
            same = same && l8[i] == l1[i] && r8[i] == r1[i];
        }
        const double snr = err > 0.0 ? 10.0 * std::log10(sig / err) : 999.0;
        const bool ok = s.minSnrDb < 0.0 ? same : snr >= s.minSnrDb;
        std::printf("%-40s K=%d vs K=1: %.1f dB%s %s\n", s.name, kStep, snr, same ? " (bit-identical)" : "", ok ? "ok" : "FAIL");
        fails += ok ? 0 : 1;
    }
    std::printf("%s comp_step\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
